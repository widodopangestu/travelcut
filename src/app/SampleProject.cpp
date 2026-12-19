#include "app/SampleProject.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <system_error>

#include "core/ProjectStore.hpp"

namespace tc {

namespace fs = std::filesystem;

namespace {

constexpr int kClipSeconds = 6;

bool is_video(const fs::path& file) {
    auto ext = file.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".mp4" || ext == ".mov" || ext == ".mts";
}

}  // namespace

const std::vector<SampleClip>& sample_clips() {
    static const std::vector<SampleClip> clips = {
        {"01-pantai.mp4", "testsrc2=size=1280x720:rate=30", 220, "2026-07-12T08:00:00Z"},
        {"02-perjalanan.mp4", "smptehdbars=size=1280x720:rate=30", 330, "2026-07-12T09:30:00Z"},
        {"03-senja.mp4", "mandelbrot=size=1280x720:rate=30", 440, "2026-07-12T17:45:00Z"},
    };
    return clips;
}

std::vector<std::string> sample_clip_args(const ToolsConfig& tools, const SampleClip& clip, const fs::path& output) {
    return {tools.ffmpeg, "-hide_banner",
            "-nostdin",   "-y",
            "-loglevel",  "error",
            "-f",         "lavfi",
            "-i",         clip.source,
            "-f",         "lavfi",
            "-i",         "sine=frequency=" + std::to_string(clip.tone_hz) + ":sample_rate=48000",
            "-t",         std::to_string(kClipSeconds),
            "-c:v",       "libx264",
            "-preset",    "veryfast",
            "-pix_fmt",   "yuv420p",
            "-c:a",       "aac",
            "-metadata",  "creation_time=" + clip.recorded_at,
            "-shortest",  output.string()};
}

fs::path sample_footage_dir(const Paths& paths) {
    return paths.root() / "contoh" / "footage";
}

Result<models::Project> create_sample_project(const Paths& paths, IProcessRunner& process, const ToolsConfig& tools,
                                              const std::optional<fs::path>& samples_dir) {
    const std::string id = samples_dir ? kSamplesProjectId : kSampleProjectId;
    std::error_code ec;
    if (fs::exists(paths.project_file(id, "project.json"), ec)) {
        return load_project(paths, id);
    }
    NewProjectOptions options;
    options.id = id;
    options.theme = models::Theme::Beach;
    options.trip_type = models::TripType::Casual;
    if (samples_dir) {
        options.name = "Contoh dari folder samples";
        options.input_dirs = {*samples_dir};
        return create_project(paths, options);
    }
    const auto dir = sample_footage_dir(paths);
    fs::create_directories(dir, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "Folder " + dir.string() + " tidak bisa dibuat.", ec.message());
    }
    for (const auto& clip : sample_clips()) {
        const auto file = dir / clip.file;
        if (fs::exists(file, ec)) {
            continue;
        }
        const auto part = dir / (clip.file + ".part.mp4");
        ProcessOptions run;
        run.timeout = std::chrono::seconds(120);  // NOLINT(readability-magic-numbers)
        auto made = process.run(sample_clip_args(tools, clip, part), run);
        if (!made || made->exit_code != 0) {
            fs::remove(part, ec);
            return make_error(
                ErrorCode::Process,
                "Klip contoh tidak bisa dibuat dengan ffmpeg. Jalankan Cek sistem untuk memeriksa ffmpeg.",
                made ? made->err : made.error().message);
        }
        fs::rename(part, file, ec);
        if (ec) {
            return make_error(ErrorCode::Io, "Klip contoh tidak bisa disimpan di " + dir.string() + ".", ec.message());
        }
    }
    options.name = "Contoh: pantai (klip fiktif)";
    options.input_dirs = {dir};
    return create_project(paths, options);
}

std::optional<fs::path> find_samples_dir(const fs::path& base) {
    std::error_code ec;
    const auto dir = base / "samples";
    if (!fs::is_directory(dir, ec)) {
        return std::nullopt;
    }
    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (entry.is_regular_file(ec) && is_video(entry.path())) {
            return fs::weakly_canonical(dir, ec);
        }
    }
    return std::nullopt;
}

}  // namespace tc
