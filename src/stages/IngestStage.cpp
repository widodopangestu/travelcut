#include "stages/IngestStage.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <set>
#include <system_error>

#include "core/ClipOrder.hpp"
#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "core/TimeUtil.hpp"
#include "services/FFmpeg.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kProxyBytesPerSecond = 2.6e6 / 8.0;  // ~2.5 Mbit/s video + 128 kbit/s audio
constexpr double kSpeechBytesPerSecond = 16000.0 * 4.0;
constexpr std::uint64_t kMarginBytes = 512ULL * 1024ULL * 1024ULL;
constexpr double kProbeShare = 10.0;  // percent of the stage spent on ffprobe
constexpr double kBytesPerGb = 1e9;

std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

bool is_hidden(const fs::path& p) {
    const auto name = p.filename().string();
    return !name.empty() && name.front() == '.';
}

std::string gb(std::uint64_t bytes) {
    return std::format("{:.1f} GB", static_cast<double>(bytes) / kBytesPerGb);
}

fs::path clips_file(const StageContext& ctx) {
    return ctx.paths.project_file(ctx.project, models::DocumentTraits<models::ClipList>::file_name);
}

std::optional<std::string> file_time(const fs::path& file) {
    std::error_code ec;
    const auto t = fs::last_write_time(file, ec);
    if (ec) {
        return std::nullopt;
    }
    const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(t);
    return iso8601_utc(sys);
}

}  // namespace

bool is_supported_video(const fs::path& file) {
    static const std::set<std::string> extensions = {".mp4", ".mov", ".mts", ".m2ts", ".m4v", ".avi", ".mkv"};
    return extensions.contains(lower(file.extension().string()));
}

std::vector<fs::path> find_videos(const std::vector<fs::path>& input_dirs) {
    std::vector<fs::path> files;
    for (const auto& dir : input_dirs) {
        std::error_code ec;
        fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const auto& entry = *it;
            if (is_hidden(entry.path())) {
                if (entry.is_directory(ec)) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (entry.is_regular_file(ec) && is_supported_video(entry.path())) {
                files.push_back(entry.path());
            }
        }
    }
    std::ranges::sort(files);
    files.erase(std::ranges::unique(files).begin(), files.end());
    return files;
}

std::uint64_t estimate_work_bytes(const std::vector<double>& durations_s) {
    double total = 0.0;
    double longest = 0.0;
    for (const double d : durations_s) {
        total += d;
        longest = std::max(longest, d);
    }
    return static_cast<std::uint64_t>(total * kProxyBytesPerSecond + longest * kSpeechBytesPerSecond) + kMarginBytes;
}

bool IngestStage::is_complete(const StageContext& ctx) const {
    auto clips = load_document<models::ClipList>(clips_file(ctx));
    if (!clips || clips->clips.empty()) {
        return false;
    }
    const auto dir = ctx.paths.project_dir(ctx.project);
    std::error_code ec;
    return std::ranges::all_of(clips->clips, [&](const models::Clip& c) {
        return c.proxy_path && fs::is_regular_file(dir / *c.proxy_path, ec);
    });
}

Result<void> IngestStage::run(StageContext& ctx) {
    auto project = load_project(ctx.paths, ctx.project);
    if (!project) {
        return tl::unexpected(project.error());
    }
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    std::vector<fs::path> inputs;
    for (const auto& dir : project->input_dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            return make_error(ErrorCode::NotFound, "Folder footage " + dir +
                                                       " tidak ditemukan. Sambungkan lagi disk-nya, lalu jalankan "
                                                       "ulang travelcut run " +
                                                       ctx.project + ".");
        }
        if (path_is_within(project_dir, dir)) {
            return make_error(ErrorCode::InvalidArgument,
                              "Folder kerja proyek berada di dalam folder footage " + dir +
                                  ". Folder footage harus tetap utuh, jadi pindahkan folder data dengan --data-dir.");
        }
        inputs.emplace_back(dir);
    }

    const auto files = find_videos(inputs);
    if (files.empty()) {
        return make_error(ErrorCode::NotFound,
                          "Tidak ada video (.MP4, .MOV, .MTS) di folder footage proyek ini. Periksa folder yang "
                          "dipakai di travelcut new.");
    }

    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    models::ClipList list;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Ingest dibatalkan.");
        }
        const auto& file = files[i];
        ctx.report(name(), kProbeShare * static_cast<double>(i) / static_cast<double>(files.size()),
                   std::format("Membaca metadata {}/{}: {}", i + 1, files.size(), file.filename().string()));
        auto info = ffmpeg.probe(file, ctx.stop);
        if (!info) {
            if (info.error().code == ErrorCode::NotFound || info.error().code == ErrorCode::Cancelled) {
                return tl::unexpected(info.error());
            }
            ctx.log.warn("{} dilewati: {} {}", file.string(), info.error().message, info.error().detail);
            list.skipped.push_back(models::SkippedFile{file.string(), info.error().message});
            continue;
        }
        models::Clip clip;
        clip.source_path = file.string();
        clip.id = clip_id_for(clip.source_path);
        clip.device = device_name(info->make, info->model, file.extension().string());
        clip.recorded_at = info->recorded_at;
        if (!clip.recorded_at) {
            clip.recorded_at = file_time(file);
            clip.time_source = models::TimeSource::FileTime;
        }
        clip.duration_s = info->duration_s;
        clip.width = info->display_width();
        clip.height = info->display_height();
        clip.fps = std::round(info->fps * 1000.0) / 1000.0;  // NOLINT(readability-magic-numbers)
        clip.rotation = info->rotation;
        clip.has_audio = info->has_audio;
        clip.video_codec = info->video_codec;
        if (info->latitude && info->longitude) {
            clip.gps = models::GpsPoint{*info->latitude, *info->longitude};
        }
        std::error_code ec;
        clip.size_bytes = fs::file_size(file, ec);
        list.clips.push_back(std::move(clip));
    }
    if (list.clips.empty()) {
        return make_error(ErrorCode::Unsupported, "Semua file video gagal dibaca. Lihat log proyek untuk detailnya.");
    }
    apply_clock_offsets(list, project->camera_offsets_s);

    std::vector<double> durations;
    double total_duration = 0.0;
    for (const auto& c : list.clips) {
        durations.push_back(c.duration_s);
        total_duration += c.duration_s;
    }
    const auto needed = estimate_work_bytes(durations);
    std::error_code ec;
    fs::create_directories(project_dir / "proxy", ec);
    if (const auto free = system_.free_disk_bytes(project_dir); free && *free < needed) {
        return make_error(ErrorCode::Io, "Ruang disk tidak cukup: perlu sekitar " + gb(needed) +
                                             " untuk proxy dan file kerja, tersedia " + gb(*free) + " di " +
                                             project_dir.string() +
                                             ". Kosongkan disk atau pindahkan folder data dengan --data-dir.");
    }
    ctx.log.info("ingest: {} klip, {:.0f} detik, perkiraan ruang kerja {}", list.clips.size(), total_duration,
                 gb(needed));

    double done_duration = 0.0;
    for (std::size_t i = 0; i < list.clips.size(); ++i) {
        auto& clip = list.clips[i];
        const fs::path relative = fs::path("proxy") / (clip.id + ".mp4");
        const fs::path proxy = project_dir / relative;
        if (!fs::is_regular_file(proxy, ec)) {
            const fs::path part = project_dir / "proxy" / (clip.id + ".part.mp4");
            const double base = kProbeShare + (100.0 - kProbeShare) * done_duration / total_duration;  // NOLINT
            const double share = (100.0 - kProbeShare) * clip.duration_s / total_duration;             // NOLINT
            const std::string message = std::format("Membuat proxy {}/{}: {}", i + 1, list.clips.size(),
                                                    fs::path(clip.source_path).filename().string());
            ctx.report(name(), base, message);
            auto made = ffmpeg.run(
                proxy_args(ctx.config.tools, clip.source_path, part, clip.has_audio), clip.duration_s,
                [&](double percent) { ctx.report(name(), base + share * percent / 100.0, message); },  // NOLINT
                ctx.stop, "membuat proxy " + fs::path(clip.source_path).filename().string());
            if (!made) {
                fs::remove(part, ec);
                return tl::unexpected(made.error());
            }
            fs::rename(part, proxy, ec);
            if (ec) {
                return make_error(ErrorCode::Io, "Proxy " + proxy.filename().string() + " tidak bisa disimpan.",
                                  ec.message());
            }
        }
        clip.proxy_path = relative.generic_string();
        done_duration += clip.duration_s;
        // Saved after every proxy so an interrupted ingest shows what is already done.
        if (auto saved = save_document(clips_file(ctx), list); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    if (auto saved = save_document(clips_file(ctx), list); !saved) {
        return tl::unexpected(saved.error());
    }
    if (project->status == models::ProjectStatus::Planned) {
        project->status = models::ProjectStatus::Recorded;
        if (auto saved = save_project(ctx.paths, *project); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    for (const auto& skipped : list.skipped) {
        ctx.log.warn("dilewati: {} ({})", skipped.source_path, skipped.reason);
    }
    ctx.report(name(), 100.0, std::format("{} klip siap", list.clips.size()));  // NOLINT
    return {};
}

}  // namespace tc
