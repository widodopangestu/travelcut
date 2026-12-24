#include "stages/RenderStage.hpp"

#include <cmath>
#include <format>
#include <fstream>
#include <set>

#include "core/Config.hpp"
#include "core/Document.hpp"
#include "core/Hash.hpp"
#include "core/ImageSize.hpp"
#include "core/Subtitles.hpp"
#include "core/TimeUtil.hpp"
#include "core/Timeline.hpp"
#include "services/Magick.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PlanStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kSegmentsShare = 55.0;
constexpr double kSectionsShare = 3.0;
constexpr double kFinalShare = 30.0;
constexpr double kMeasureShare = 5.0;
constexpr double kFull = 100.0;
constexpr double kTextStart = 0.5;
constexpr double kTextEndGap = 0.3;
constexpr double kMinTextTime = 1.0;
constexpr double kDiskMargin = 1.2;
constexpr double kFinalBytesPerSecond = 9.0e6;
constexpr double kPreviewBytesPerSecond = 1.5e6;
constexpr double kTextHeightShare = 0.05;  // location text: 5% of the picture height
constexpr double kLineHeight = 1.3;        // rendered caption height per line, in point sizes
constexpr int kRenderVersion = 2;          // 2: end-screen background (Fase 6B)
constexpr std::string_view kEndScreenImage = "end_screen.png";
constexpr double kTextWidthShare = 0.6;

// Everything a render depends on, loaded from the project; no external programs run here.
struct RenderJob {
    PlanInputs inputs;
    models::EditPlan plan;
    models::MusicPlan music;
    Style style;
    std::optional<models::Transcript> transcript;
    Timeline timeline;
    std::string hash;
    std::string base_name;  // "<project>.<format>[.preview]"
    fs::path info_file;
    fs::path output;
    fs::path srt;
    fs::path temp_dir;
    bool burn{false};
};

Result<RenderJob> prepare(const StageContext& ctx, const RenderOptions& options) {
    RenderJob job;
    auto inputs = load_plan_inputs(ctx.paths, ctx.project, options.format);
    if (!inputs) {
        return tl::unexpected(inputs.error());
    }
    job.inputs = std::move(*inputs);
    auto check = load_valid_plan(ctx.paths, job.inputs);
    if (!check) {
        return tl::unexpected(check.error());
    }
    job.plan = std::move(check->plan);
    const auto music_file = ctx.paths.project_file(ctx.project, models::DocumentTraits<models::MusicPlan>::file_name);
    auto music = load_document<models::MusicPlan>(music_file);
    if (!music || music->plan_hash != plan_fingerprint(job.plan) || music->format != job.inputs.format.id) {
        return make_error(ErrorCode::NotFound,
                          "Pilihan musik belum dibuat untuk rencana edit ini. Jalankan: "
                          "travelcut render " +
                              ctx.project + (options.preview ? " --preview" : ""));
    }
    job.music = std::move(*music);
    auto style = load_style(ctx.paths.style_file());
    if (!style) {
        return tl::unexpected(style.error());
    }
    job.style = std::move(*style);
    job.transcript = job.inputs.transcript;
    job.burn = options.burn_subtitles.value_or(ctx.config.render.burn_subtitles);
    job.timeline = make_timeline(job.plan, ctx.config.render.transition_s);

    const auto& fmt = job.inputs.format.id;
    job.base_name = ctx.project + "." + fmt + (options.preview ? ".preview" : "");
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    job.info_file = project_dir / models::render_info_file(fmt, options.preview);
    job.output = project_dir / "output" / (job.base_name + ".mp4");
    job.srt = project_dir / "output" / (job.base_name + ".srt");
    job.temp_dir = project_dir / "render" / (fmt + (options.preview ? "-preview" : ""));

    nlohmann::json key = {{"plan", plan_fingerprint(job.plan)},
                          {"music", nlohmann::json(job.music).dump()},
                          {"preview", options.preview},
                          {"aspect", job.inputs.format.aspect},
                          {"theme", job.inputs.project.theme},
                          {"transition", ctx.config.render.transition_s},
                          {"burn", job.burn},
                          {"text", nlohmann::json(job.style.location_text).dump()},
                          {"font", job.style.fonts.body},
                          {"color", job.style.colors.text},
                          {"end_screen", job.inputs.format.end_screen_s},
                          {"version", kRenderVersion}};
    // A new or changed brand background renders again.
    std::error_code ec;
    if (const auto image = ctx.paths.brand_dir() / kEndScreenImage; fs::is_regular_file(image, ec)) {
        key["end_screen_image"] = {fs::file_size(image, ec), fs::last_write_time(image, ec).time_since_epoch().count()};
    }
    for (const auto& c : job.inputs.clips.clips) {
        key["clips"].push_back(c.source_path);
    }
    job.hash = fingerprint(key.dump());
    return job;
}

const models::Clip* find_clip(const PlanInputs& in, const std::string& id) {
    const auto it = std::ranges::find_if(in.clips.clips, [&](const auto& c) { return c.id == id; });
    return it == in.clips.clips.end() ? nullptr : &*it;
}

std::string file_key(const std::vector<std::string>& args) {
    std::string joined;
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {  // the output path is not part of the key
        joined += args[i] + '\n';
    }
    return fingerprint(joined).substr(0, 12);  // NOLINT(readability-magic-numbers)
}

Result<void> write_text(const fs::path& file, const std::string& text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) {
        return make_error(ErrorCode::Io, "File " + file.string() + " tidak bisa ditulis.");
    }
    return {};
}

// Runs ffmpeg into `target` through a temporary name, so a half-written file is never reused.
Result<std::string> produce(FFmpegRunner& ffmpeg, std::vector<std::string> args, const fs::path& target,
                            double duration, const PercentCallback& on_percent, const std::stop_token& stop,
                            std::string_view label, const std::optional<fs::path>& working_dir = std::nullopt) {
    const fs::path tmp = target.parent_path() / (target.stem().string() + ".tmp" + target.extension().string());
    args.back() = tmp.string();
    auto run = ffmpeg.run_capture(args, duration, on_percent, stop, label, working_dir);
    if (!run) {
        std::error_code ec;
        fs::remove(tmp, ec);
        return tl::unexpected(run.error());
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "File " + target.string() + " tidak bisa disimpan.", ec.message());
    }
    return std::move(*run);
}

std::string gb(std::uint64_t bytes) {
    return std::format("{:.1f} GB", static_cast<double>(bytes) / 1e9);  // NOLINT(readability-magic-numbers)
}

}  // namespace

std::uint64_t render_disk_estimate(double duration_s, bool preview) {
    const double per_second = preview ? kPreviewBytesPerSecond : kFinalBytesPerSecond;
    return static_cast<std::uint64_t>(duration_s * per_second * kDiskMargin);
}

bool RenderStage::is_complete(const StageContext& ctx) const {
    auto job = prepare(ctx, options_);
    if (!job) {
        return false;
    }
    auto info = load_document<models::RenderInfo>(job->info_file);
    std::error_code ec;
    return info && info->input_hash == job->hash && fs::is_regular_file(job->output, ec);
}

Result<VideoEncoder> RenderStage::pick_encoder(const StageContext& ctx, FFmpegRunner& ffmpeg) const {
    const auto& wanted = ctx.config.render.encoder;
    if (wanted == "libx264") {
        return VideoEncoder::X264;
    }
    auto probe = process_.run(nvenc_probe_args(ffmpeg.tools()), ProcessOptions::with_timeout(std::chrono::seconds(30)));
    const bool works = probe && probe->exit_code == 0;
    if (works) {
        return VideoEncoder::Nvenc;
    }
    if (wanted == "nvenc") {
        ctx.log.warn(
            "NVENC diminta di config.yaml tetapi tidak bisa dipakai di komputer ini; render memakai CPU "
            "(libx264).");
    }
    return VideoEncoder::X264;
}

Result<void> RenderStage::run(StageContext& ctx) {
    auto prepared = prepare(ctx, options_);
    if (!prepared) {
        return tl::unexpected(prepared.error());
    }
    RenderJob& job = *prepared;
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    std::vector<std::string> warnings = job.music.warnings;

    // ---- disk space
    const auto needed = render_disk_estimate(job.timeline.duration_s, options_.preview);
    if (const auto free = system_.free_disk_bytes(project_dir); free && *free < needed) {
        return make_error(ErrorCode::Io, "Ruang disk tidak cukup untuk render: perlu sekitar " + gb(needed) +
                                             ", tersedia " + gb(*free) +
                                             ". Kosongkan disk atau pindahkan folder data dengan --data-dir.");
    }
    std::error_code ec;
    fs::create_directories(job.temp_dir, ec);
    fs::create_directories(job.output.parent_path(), ec);

    // ---- GPU: one heavy job at a time, Ollama's models out of memory first
    GpuSlot gpu_slot;
    if (gpu_ != nullptr) {
        auto slot = gpu_->acquire("render", ctx.log, ctx.stop);
        if (!slot) {
            return tl::unexpected(slot.error());
        }
        gpu_slot = std::move(*slot);
    }
    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    auto encoder = pick_encoder(ctx, ffmpeg);
    if (!encoder) {
        return tl::unexpected(encoder.error());
    }
    auto settings = render_settings(job.inputs.format.aspect, options_.preview, *encoder, job.inputs.project.theme);
    ctx.log.info(
        "Render {}x{} {} fps dengan {}, {:.0f} dtk, preset warna {}", settings.width, settings.height, settings.fps,
        encoder_name(*encoder), job.timeline.duration_s,
        color_preset_name(job.inputs.project.theme).empty() ? "-" : color_preset_name(job.inputs.project.theme));

    // ---- segments
    std::set<std::string> keep;  // files in temp_dir that belong to this render
    std::vector<std::vector<std::string>> section_files(job.plan.sections.size());
    double done = 0.0;
    const double total = std::max(job.timeline.duration_s, 1.0);
    TextImageStyle text_style{job.style.colors.text.empty() ? "#FFFFFF" : job.style.colors.text,
                              job.style.fonts.body.empty() ? default_text_font() : job.style.fonts.body,
                              static_cast<int>(std::lround(settings.height * kTextHeightShare)),
                              static_cast<int>(std::lround(settings.width * kTextWidthShare))};
    bool magick_failed = false;
    std::vector<models::TextPlacement> overlays;
    std::size_t index = 0;
    for (std::size_t si = 0; si < job.plan.sections.size(); ++si) {
        for (const auto& seg : job.plan.sections[si].segments) {
            ++index;
            if (ctx.stop.stop_requested()) {
                return make_error(ErrorCode::Cancelled, "Render dibatalkan.");
            }
            const auto* clip = find_clip(job.inputs, seg.clip_id);
            SegmentSource source{clip->source_path, seg.start_s,  seg.end_s - seg.start_s,
                                 clip->width,       clip->height, clip->has_audio};
            std::optional<TextOverlay> overlay;
            if (seg.location_text && !seg.location_text->empty() && !magick_failed) {
                const auto png_args = location_text_args(ctx.config.tools, *seg.location_text, text_style, "x.png");
                const auto png = job.temp_dir / ("text-" + file_key(png_args) + ".png");
                keep.insert(png.filename().string());
                if (!fs::exists(png)) {
                    const auto make_png = [&] {
                        return process_.run(location_text_args(ctx.config.tools, *seg.location_text, text_style, png),
                                            ProcessOptions::with_timeout(std::chrono::seconds(60)));
                    };
                    auto made = make_png();
                    if ((!made || made->exit_code != 0) && job.style.fonts.body.empty() && !text_style.font.empty()) {
                        ctx.log.debug("Font {} tidak tersedia; dicoba dengan font bawaan ImageMagick", text_style.font);
                        text_style.font.clear();  // the default font is missing: let ImageMagick choose
                        made = make_png();
                    }
                    if (!made || made->exit_code != 0) {
                        if (made) {
                            ctx.log.debug("magick: {}", made->err);
                        }
                        magick_failed = true;
                        warnings.emplace_back(
                            "Teks lokasi tidak bisa dibuat dengan ImageMagick (magick); video "
                            "dirender tanpa teks lokasi. Jalankan travelcut doctor.");
                        ctx.log.warn("{}", warnings.back());
                    }
                }
                if (!magick_failed) {
                    const double from = source.duration_s > kTextStart + kMinTextTime + kTextEndGap ? kTextStart : 0.0;
                    const double to = std::min(source.duration_s - (from > 0.0 ? kTextEndGap : 0.0),
                                               from + job.style.location_text.duration_s);
                    overlay = TextOverlay{png, from, to};
                    // Record where the text lands in the finished video (safe-area check).
                    const auto [png_width, png_height] = png_size(png).value_or(std::pair{0, 0});
                    const double at =
                        index <= job.timeline.segments.size() ? job.timeline.segments[index - 1].start_s : 0.0;
                    overlays.push_back(
                        {"teks_lokasi", *seg.location_text, at + from, at + to, overlay_margin_x(settings),
                         overlay_bottom_y(settings) - png_height, png_width, png_height,
                         std::max(1,
                                  static_cast<int>(std::lround(png_height / (text_style.point_size * kLineHeight))))});
                }
            }
            auto args = segment_args(ctx.config.tools, settings, source, overlay, "x.mkv");
            const auto file = job.temp_dir / std::format("seg-{:03}-{}.mkv", index, file_key(args));
            keep.insert(file.filename().string());
            section_files[si].push_back(file.filename().string());
            const double base = done;
            if (!fs::exists(file)) {
                ctx.report(name(), kSegmentsShare * base / total,
                           std::format("Memotong segmen {}/{}", index, job.timeline.segments.size()));
                auto made = produce(
                    ffmpeg, args, file, source.duration_s,
                    [&](double p) {
                        ctx.report(name(), kSegmentsShare * (base + source.duration_s * p / kFull) / total,
                                   std::format("Memotong segmen {}/{}", index, job.timeline.segments.size()));
                    },
                    ctx.stop, "memotong segmen " + seg.id);
                if (!made) {
                    return tl::unexpected(made.error());
                }
            }
            done += source.duration_s;
        }
    }

    // ---- sections: segments joined without re-encoding
    ctx.report(name(), kSegmentsShare, "Menggabungkan segmen per bagian");
    FinalInputs final_in;
    final_in.transition_s = job.timeline.transition_s;
    final_in.end_screen_s = job.inputs.format.end_screen_s;
    if (const auto image = ctx.paths.brand_dir() / kEndScreenImage; fs::is_regular_file(image, ec)) {
        final_in.end_screen_image = image;
    }
    for (std::size_t si = 0; si < section_files.size(); ++si) {
        const auto list = job.temp_dir / std::format("section-{:02}.txt", si + 1);
        if (auto w = write_text(list, concat_list(section_files[si])); !w) {
            return tl::unexpected(w.error());
        }
        const auto file = job.temp_dir / std::format("section-{:02}.mkv", si + 1);
        auto joined = produce(ffmpeg, concat_args(ctx.config.tools, list, "x.mkv"), file, 0.0, {}, ctx.stop,
                              "menggabungkan bagian " + job.plan.sections[si].id);
        if (!joined) {
            return tl::unexpected(joined.error());
        }
        final_in.sections.push_back(file);
        const auto& s = job.timeline.sections[si];
        final_in.section_lengths.push_back(s.end_s - s.start_s);
    }

    // ---- music
    models::MusicLibrary library;
    if (auto loaded = load_document<models::MusicLibrary>(ctx.paths.music_library_file())) {
        library = std::move(*loaded);
    }
    models::MusicPlan usable_music = job.music;
    usable_music.cues.clear();
    std::vector<fs::path> track_files;
    for (const auto& cue : job.music.cues) {
        const auto t = std::ranges::find_if(library.tracks, [&](const auto& x) { return x.id == cue.track_id; });
        const auto file = t == library.tracks.end() ? fs::path() : track_path(ctx.paths, *t);
        if (t == library.tracks.end() || !fs::is_regular_file(file, ec)) {
            warnings.push_back("Lagu \"" + cue.track_id + "\" untuk bagian " + cue.section_id +
                               " tidak ditemukan; bagian itu tanpa musik.");
            ctx.log.warn("{}", warnings.back());
            continue;
        }
        usable_music.cues.push_back(cue);
        track_files.push_back(file);
    }
    final_in.music = music_spans(usable_music, job.timeline.sections, track_files);

    // ---- subtitles (always as .srt next to the video; burned in on request)
    std::optional<std::string> srt_rel;
    if (job.transcript) {
        SubtitleOptions sub_options;
        sub_options.max_chars_per_line = job.style.subtitles.max_chars_per_line;
        sub_options.max_lines = job.style.subtitles.max_lines;
        const auto cues = timeline_cues(job.plan, job.timeline, *job.transcript, sub_options);
        if (!cues.empty()) {
            if (auto w = write_text(job.srt, to_srt(cues)); !w) {
                return tl::unexpected(w.error());
            }
            srt_rel = fs::relative(job.srt, project_dir).generic_string();
            if (job.burn) {
                if (auto w = write_text(job.temp_dir / "subtitles.srt", to_srt(cues)); !w) {
                    return tl::unexpected(w.error());
                }
                final_in.subtitles_file = "subtitles.srt";
            }
        }
    }

    // ---- final picture and mix
    const double length = job.timeline.duration_s;
    const auto timeline_file = job.temp_dir / "timeline.mkv";
    const double final_base = kSegmentsShare + kSectionsShare;
    ctx.report(name(), final_base, "Menyusun video akhir");
    auto mixed = produce(
        ffmpeg, final_args(ctx.config.tools, final_in, settings, "x.mkv"), timeline_file, length,
        [&](double p) { ctx.report(name(), final_base + kFinalShare * p / kFull, "Menyusun video akhir"); }, ctx.stop,
        "menyusun video akhir", job.temp_dir);
    if (!mixed) {
        return tl::unexpected(mixed.error());
    }

    // ---- loudness, two passes
    const double measure_base = final_base + kFinalShare;
    ctx.report(name(), measure_base, "Mengukur loudness");
    auto measured_log = ffmpeg.run_capture(
        loudnorm_measure_args(ctx.config.tools, timeline_file), length,
        [&](double p) { ctx.report(name(), measure_base + kMeasureShare * p / kFull, "Mengukur loudness"); }, ctx.stop,
        "mengukur loudness");
    if (!measured_log) {
        return tl::unexpected(measured_log.error());
    }
    auto measured = parse_loudnorm(*measured_log);
    if (!measured) {
        return tl::unexpected(measured.error());
    }
    const double apply_base = measure_base + kMeasureShare;
    ctx.report(name(), apply_base, "Menyamakan loudness ke -14 LUFS");
    auto applied = produce(
        ffmpeg, loudnorm_apply_args(ctx.config.tools, timeline_file, *measured, "x.mp4"), job.output, length,
        [&](double p) {
            ctx.report(name(), apply_base + (kFull - apply_base) * p / kFull, "Menyamakan loudness ke -14 LUFS");
        },
        ctx.stop, "menyamakan loudness");
    if (!applied) {
        return tl::unexpected(applied.error());
    }

    // ---- record the result
    models::RenderInfo info;
    info.format = job.inputs.format.id;
    info.preview = options_.preview;
    info.output = fs::relative(job.output, project_dir).generic_string();
    info.subtitles = srt_rel;
    info.subtitles_burned = final_in.subtitles_file.has_value();
    info.duration_s = length;
    if (auto probed = ffmpeg.probe(job.output, ctx.stop)) {
        info.duration_s = probed->duration_s;
    }
    info.width = settings.width;
    info.height = settings.height;
    info.fps = settings.fps;
    info.encoder = encoder_name(*encoder);
    info.plan_hash = plan_fingerprint(job.plan);
    info.input_hash = job.hash;
    info.rendered_at = now_iso8601_utc();
    info.sections = job.timeline.sections;
    info.segments = job.timeline.segments;
    if (auto out = parse_loudnorm(*applied); out && out->output_i && std::isfinite(*out->output_i)) {
        info.loudness = models::Loudness{*out->output_i, out->output_tp.value_or(0.0), out->output_lra.value_or(0.0)};
    }
    info.end_screen_s = length > final_in.end_screen_s ? final_in.end_screen_s : 0.0;
    info.overlays = overlays;
    info.warnings = warnings;
    if (auto saved = save_document(job.info_file, info); !saved) {
        return tl::unexpected(saved.error());
    }

    // ---- tidy the temp folder: keep segments for a quick re-render, drop the rest
    for (const auto& entry : fs::directory_iterator(job.temp_dir, ec)) {
        const auto file = entry.path().filename().string();
        if (!keep.contains(file)) {
            fs::remove(entry.path(), ec);
        }
    }
    ctx.report(name(), kFull,
               std::format("Selesai: {} ({})", info.output,
                           info.loudness ? std::format("{:.1f} LUFS", info.loudness->integrated_lufs)
                                         : std::string("tanpa suara")));
    return {};
}

}  // namespace tc
