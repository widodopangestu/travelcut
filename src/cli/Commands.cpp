#include "cli/Commands.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <format>
#include <iostream>
#include <map>
#include <sstream>
#include <thread>

#include <spdlog/spdlog.h>

#if defined(_WIN32)
#include <io.h>
#define TC_ISATTY(fd) _isatty(fd)
#define TC_STDERR_FD 2
#define TC_STDOUT_FD 1
#define TC_STDIN_FD 0
#else
#include <unistd.h>
#define TC_ISATTY(fd) isatty(fd)
#define TC_STDERR_FD STDERR_FILENO
#define TC_STDOUT_FD STDOUT_FILENO
#define TC_STDIN_FD STDIN_FILENO
#endif

#include "core/Backup.hpp"
#include "core/ClipOrder.hpp"
#include "core/Document.hpp"
#include "core/Logging.hpp"
#include "core/ProjectStore.hpp"
#include "core/QualityChecker.hpp"
#include "core/QualityStandard.hpp"
#include "core/TimeUtil.hpp"
#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SpeechEngine.hpp"
#include "services/SystemProbe.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/AnalyzeStage.hpp"
#include "stages/IngestStage.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PlanStage.hpp"
#include "stages/PublishStages.hpp"
#include "stages/QualityStage.hpp"
#include "stages/RenderStage.hpp"
#include "stages/StageRunner.hpp"
#include "stages/TranscribeStage.hpp"

namespace fs = std::filesystem;

namespace tc::cli {

namespace {

constexpr int kExitOk = 0;
constexpr int kExitProblem = 1;
constexpr int kExitUsage = 2;

// Set by the SIGINT handler; a signal handler can only reach a global.
std::atomic<bool> g_interrupted{false};  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

extern "C" void on_interrupt(int /*signal*/) {
    g_interrupted.store(true);
}

void print_error(const Error& error) {
    std::cerr << "Kesalahan: " << error.message << "\n";
    if (error.code == ErrorCode::Validation && !error.detail.empty()) {
        std::cerr << error.detail;  // the list of problems is meant for the user
    } else if (!error.detail.empty()) {
        spdlog::debug("detail: {}", error.detail);
    }
}

std::optional<models::Theme> parse_theme(const std::string& text) {
    if (text == "pantai") {
        return models::Theme::Beach;
    }
    if (text == "pegunungan" || text == "gunung") {
        return models::Theme::Mountain;
    }
    if (text == "lainnya") {
        return models::Theme::Other;
    }
    return std::nullopt;
}

std::vector<std::unique_ptr<IStage>> make_stages(IProcessRunner& process, const ISystemProbe& system,
                                                 const Paths& paths, const Config& config, LlmProviders& llm,
                                                 GpuScheduler& gpu, const RenderOptions& render,
                                                 const QualityThresholds& footage) {
    std::vector<std::unique_ptr<IStage>> stages;
    stages.push_back(std::make_unique<IngestStage>(process, system));
    const fs::path model = paths.models_dir() / config.whisper.model;
    stages.push_back(std::make_unique<TranscribeStage>(process, [model] { return make_whisper_engine(model); }, &gpu));
    stages.push_back(
        std::make_unique<AnalyzeStage>(process, [&llm](std::string_view task) { return llm.for_task(task); }, footage));
    stages.push_back(std::make_unique<PlanStage>([&llm](std::string_view task) { return llm.for_task(task); }));
    stages.push_back(std::make_unique<MusicStage>(process, render.format));
    stages.push_back(std::make_unique<RenderStage>(process, system, &gpu, render));
    const auto for_task = [&llm](std::string_view task) { return llm.for_task(task); };
    stages.push_back(std::make_unique<ThumbnailStage>(process, for_task, render.format));
    stages.push_back(std::make_unique<MetadataStage>(for_task, render.format));
    stages.push_back(std::make_unique<QualityStage>(process, QualityOptions{render.preview, render.format}));
    return stages;
}

// Prints progress on one line in a terminal, or a line per 10% step otherwise.
class ProgressPrinter {
public:
    ProgressPrinter() : tty_(TC_ISATTY(TC_STDERR_FD) != 0) {}
    ProgressPrinter(const ProgressPrinter&) = delete;
    ProgressPrinter& operator=(const ProgressPrinter&) = delete;
    ProgressPrinter(ProgressPrinter&&) = delete;
    ProgressPrinter& operator=(ProgressPrinter&&) = delete;
    ~ProgressPrinter() { end_line(); }

    void operator()(const StageProgress& p) {
        const int whole = static_cast<int>(p.percent);
        if (tty_) {
            const auto now = std::chrono::steady_clock::now();
            if (p.message == last_message_ && whole == last_percent_ && now - last_print_ < std::chrono::seconds(1)) {
                return;
            }
            last_print_ = now;
            std::string line = std::format("[{}] {:3d}% {}", p.stage, whole, p.message);
            constexpr std::size_t kWidth = 100;
            if (line.size() > kWidth) {
                line.resize(kWidth);
            }
            std::cerr << "\r\033[K" << line << std::flush;
            open_ = true;
        } else if (p.message != last_message_ || whole / 10 != last_percent_ / 10) {  // NOLINT
            std::cerr << std::format("[{}] {:3d}% {}\n", p.stage, whole, p.message);
        }
        last_message_ = p.message;
        last_percent_ = whole;
    }

    void end_line() {
        if (open_) {
            std::cerr << "\n";
            open_ = false;
        }
    }

private:
    bool tty_;
    bool open_{false};
    std::string last_message_;
    int last_percent_{-1};
    std::chrono::steady_clock::time_point last_print_;
};

}  // namespace

std::vector<std::string> pipeline_stage_names() {
    return {"ingest", "transcribe", "analyze", "plan", "music", "render", "thumbnail", "metadata", "check"};
}

int cmd_new(const Paths& paths, const NewArgs& args) {
    NewProjectOptions options;
    options.id = args.project;
    if (!args.name.empty()) {
        options.name = args.name;
    }
    for (const auto& input : args.inputs) {
        options.input_dirs.emplace_back(input);
    }
    options.format = args.format;
    const auto theme = parse_theme(args.theme);
    if (!theme) {
        std::cerr << "Kesalahan: tema \"" << args.theme
                  << "\" tidak dikenal. Pilih pantai, pegunungan, atau lainnya.\n";
        return kExitProblem;
    }
    options.theme = *theme;
    options.trip_type = args.casual ? models::TripType::Casual : models::TripType::FullShoot;
    auto project = create_project(paths, options);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    std::cout << "Proyek \"" << project->id << "\" dibuat di " << paths.project_dir(project->id).string() << "\n"
              << "Folder footage (hanya dibaca, tidak pernah diubah):\n";
    for (const auto& dir : project->input_dirs) {
        std::cout << "  - " << dir << "\n";
    }
    std::cout << "Langkah berikutnya: travelcut run " << project->id << "\n";
    return kExitOk;
}

namespace {

void print_render_result(const Paths& paths, const std::string& project, const std::string& format, bool preview) {
    auto info =
        load_document<models::RenderInfo>(paths.project_file(project, models::render_info_file(format, preview)));
    if (!info) {
        return;
    }
    const auto dir = paths.project_dir(project);
    std::cout << "Video: " << (dir / info->output).string() << "\n";
    if (const auto& srt = info->subtitles; srt.has_value()) {
        std::cout << "Subtitle: " << (dir / srt.value()).string()
                  << (info->subtitles_burned ? " (juga dibakar ke video)" : "") << "\n";
    }
    std::cout << std::format("Durasi {}:{:02}, {}x{}, {}", static_cast<int>(info->duration_s) / 60,  // NOLINT
                             static_cast<int>(info->duration_s) % 60, info->width, info->height,     // NOLINT
                             info->encoder);
    if (const auto& loudness = info->loudness; loudness.has_value()) {
        std::cout << std::format(", loudness {:.1f} LUFS", loudness.value().integrated_lufs);
    }
    std::cout << "\n";
    for (const auto& w : info->warnings) {
        std::cout << "  ! " << w << "\n";
    }
}

int run_pipeline(const Paths& paths, const Config& config, const std::string& project_id, const RunOptions& options,
                 const RenderOptions& render, bool verbose) {
    auto project = load_project(paths, project_id);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    RunArgs args;
    args.project = project_id;
    auto log = project_logger(paths, args.project);
    log->set_level(verbose ? spdlog::level::debug : spdlog::level::info);
    ReprocProcessRunner process;
    const SystemProbe system;
    CprHttpClient http;
    LlmProviders llm(config, http);
    GpuScheduler gpu(&llm.model_releaser());
    auto standard =
        load_quality_standard(paths.quality_file(), render.format.empty() ? project->format : render.format);
    if (!standard) {
        print_error(standard.error());
        return kExitProblem;
    }
    StageRunner runner(make_stages(process, system, paths, config, llm, gpu, render, standard->footage));

    std::stop_source stop;
    g_interrupted.store(false);
    const auto previous = std::signal(SIGINT, on_interrupt);
    std::jthread watcher([&stop](const std::stop_token& done) {
        while (!done.stop_requested()) {
            if (g_interrupted.load()) {
                stop.request_stop();
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));  // NOLINT
        }
    });

    ProgressPrinter printer;
    StageContext ctx{paths,           config, args.project, *log, [&printer](const StageProgress& p) { printer(p); },
                     stop.get_token()};
    const auto started = std::chrono::steady_clock::now();
    auto summary = runner.run(ctx, options);
    printer.end_line();
    watcher.request_stop();
    (void)std::signal(SIGINT, previous);

    if (!summary) {
        if (summary.error().code == ErrorCode::Cancelled) {
            std::cerr << "Dibatalkan. Hasil yang sudah selesai tetap tersimpan; jalankan travelcut run " << args.project
                      << " untuk melanjutkan.\n";
        } else {
            print_error(summary.error());
            std::cerr << "Log proyek: " << paths.project_logs_dir(args.project).string() << "\n";
        }
        return kExitProblem;
    }
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count();
    for (const auto& name : summary->skipped) {
        std::cout << "  - " << name << ": sudah selesai sebelumnya, dilewati\n";
    }
    for (const auto& name : summary->ran) {
        std::cout << "  ✔ " << name << "\n";
    }
    std::cout << std::format("Selesai dalam {}:{:02}. Hasil ada di {}\n", seconds / 60, seconds % 60,  // NOLINT
                             paths.project_dir(args.project).string());
    if (std::ranges::find(summary->ran, "render") != summary->ran.end() ||
        std::ranges::find(summary->skipped, "render") != summary->skipped.end()) {
        print_render_result(paths, args.project, render.format.empty() ? project->format : render.format,
                            render.preview);
    }
    const auto done = [&](std::string_view stage) {
        return std::ranges::find(summary->ran, stage) != summary->ran.end() ||
               std::ranges::find(summary->skipped, stage) != summary->skipped.end();
    };
    if (done("thumbnail")) {
        if (auto set = load_document<models::ThumbnailSet>(
                paths.project_file(args.project, models::DocumentTraits<models::ThumbnailSet>::file_name))) {
            for (const auto& t : set->items) {
                std::cout << "Thumbnail: " << (paths.project_dir(args.project) / t.file).string() << " (" << t.text
                          << ")\n";
            }
        }
    }
    if (done("metadata")) {
        std::cout << "Judul, deskripsi, tag, chapter: " << (paths.project_dir(args.project) / "youtube.txt").string()
                  << "\n";
    }
    if (done("check")) {
        if (auto report = load_document<models::QualityReport>(
                paths.project_file(args.project, models::DocumentTraits<models::QualityReport>::file_name))) {
            const auto c = count_findings(report->findings);
            std::cout << std::format("Pemeriksa kualitas: {} hijau, {} kuning, {} merah. Rincian: travelcut check {}\n",
                                     c.green, c.yellow, c.red, args.project);
        }
    }
    // Footage that cannot be recorded again: remind about backups.
    if (auto sources = backup_sources(*project)) {
        models::BackupStatus status;
        if (auto loaded = load_document<models::BackupStatus>(
                paths.project_file(args.project, models::DocumentTraits<models::BackupStatus>::file_name))) {
            status = std::move(*loaded);
        }
        for (const auto& w : backup_warnings(status, *sources)) {
            std::cout << "! " << w << "\n";
        }
    }
    if (auto clips = load_document<models::ClipList>(
            paths.project_file(args.project, models::DocumentTraits<models::ClipList>::file_name));
        clips && !clips->skipped.empty()) {
        std::cout << clips->skipped.size() << " file dilewati karena tidak bisa dibaca:\n";
        for (const auto& s : clips->skipped) {
            std::cout << "  - " << s.source_path << ": " << s.reason << "\n";
        }
    }
    return kExitOk;
}

}  // namespace

int cmd_run(const Paths& paths, const Config& config, const RunArgs& args, bool verbose) {
    RunOptions options;
    if (!args.from.empty()) {
        options.from = args.from;
    }
    if (!args.to.empty()) {
        options.to = args.to;
    }
    return run_pipeline(paths, config, args.project, options, RenderOptions{}, verbose);
}

int cmd_render(const Paths& paths, const Config& config, const RenderArgs& args, bool verbose) {
    RunOptions options;
    options.to = "render";
    RenderOptions render;
    render.preview = args.preview;
    render.format = args.format;
    if (args.subtitles) {
        render.burn_subtitles = true;
    }
    return run_pipeline(paths, config, args.project, options, render, verbose);
}

int cmd_check(const Paths& paths, const Config& config, const CheckArgs& args, bool verbose) {
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    auto log = project_logger(paths, args.project);
    log->set_level(verbose ? spdlog::level::debug : spdlog::level::info);
    ReprocProcessRunner process;
    ProgressPrinter printer;
    StageContext ctx{paths, config, args.project, *log, [&printer](const StageProgress& p) { printer(p); }, {}};
    QualityStage stage(process, QualityOptions{args.preview, args.format});
    auto done = stage.run(ctx);
    printer.end_line();
    if (!done) {
        print_error(done.error());
        return kExitProblem;
    }
    auto report = load_document<models::QualityReport>(
        paths.project_file(args.project, models::DocumentTraits<models::QualityReport>::file_name));
    if (!report) {
        print_error(report.error());
        return kExitProblem;
    }
    if (args.json) {
        std::cout << nlohmann::json(*report).dump(2) << "\n";
    } else {
        auto text = quality_report_text(*report, TC_ISATTY(TC_STDOUT_FD) != 0);
        for (std::size_t at = text.find("<proyek>"); at != std::string::npos; at = text.find("<proyek>", at)) {
            text.replace(at, std::string_view("<proyek>").size(), args.project);
        }
        std::cout << text;
    }
    return count_findings(report->findings).red > 0 ? kExitProblem : kExitOk;
}

int cmd_clock(const Paths& paths, const ClockArgs& args) {
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    const auto clips_path = paths.project_file(args.project, models::DocumentTraits<models::ClipList>::file_name);

    for (const auto& item : args.set) {
        const auto eq = item.rfind('=');
        const auto offset = eq == std::string::npos ? std::nullopt : parse_clock_offset(item.substr(eq + 1));
        if (!offset || eq == 0) {
            std::cerr << "Kesalahan: \"" << item
                      << "\" tidak bisa dibaca. Tulis \"<perangkat>=<selisih>\", misalnya \"GoPro HERO9=+1:00:00\" "
                         "atau \"GoPro HERO9=-90\".\n";
            return kExitProblem;
        }
        if (auto updated = set_camera_offset(paths, args.project, item.substr(0, eq), *offset); !updated) {
            print_error(updated.error());
            return kExitProblem;
        }
        std::cout << "Selisih jam " << item.substr(0, eq) << " diatur ke " << format_clock_offset(*offset) << ".\n";
    }

    if (!args.match.empty()) {
        if (args.match.size() != 2) {
            std::cerr << "Kesalahan: --match butuh dua momen, misalnya --match iphone-a1b2c3d4@12.5 "
                         "gopro-9f8e7d6c@3.0\n";
            return kExitProblem;
        }
        auto clips = load_document<models::ClipList>(clips_path);
        if (!clips) {
            print_error(clips.error());
            return kExitProblem;
        }
        std::vector<std::pair<std::string, double>> moments;
        for (const auto& m : args.match) {
            const auto at = m.rfind('@');
            const auto t = at == std::string::npos ? std::nullopt : parse_clock_offset(m.substr(at + 1));
            if (!t || at == 0) {
                std::cerr << "Kesalahan: \"" << m << "\" tidak bisa dibaca. Tulis <id klip>@<detik dalam klip>.\n";
                return kExitProblem;
            }
            moments.emplace_back(m.substr(0, at), *t);
        }
        project = load_project(paths, args.project);
        auto offset = offset_from_matching_moment(*clips, moments[0].first, moments[0].second, moments[1].first,
                                                  moments[1].second, project->camera_offsets_s);
        if (!offset) {
            print_error(offset.error());
            return kExitProblem;
        }
        const auto device =
            std::ranges::find_if(clips->clips, [&](const auto& c) { return c.id == moments[1].first; })->device;
        if (auto updated = set_camera_offset(paths, args.project, device, *offset); !updated) {
            print_error(updated.error());
            return kExitProblem;
        }
        std::cout << "Selisih jam " << device << " dihitung: " << format_clock_offset(*offset) << ".\n";
    }

    // Summary per device.
    project = load_project(paths, args.project);
    auto clips = load_document<models::ClipList>(clips_path);
    if (!clips) {
        std::cout << "Belum ada clips.json; jalankan travelcut run " << args.project
                  << " --to ingest dulu untuk melihat daftar perangkat.\n";
        return kExitOk;
    }
    struct DeviceSummary {
        int count{0};
        std::string first;
        std::string last;
        bool file_time{false};
    };
    std::map<std::string, DeviceSummary> devices;
    for (const auto& c : clips->clips) {
        auto& d = devices[c.device];
        ++d.count;
        const auto t = c.recorded_at_corrected.value_or("");
        if (!t.empty() && (d.first.empty() || t < d.first)) {
            d.first = t;
        }
        d.last = std::max(d.last, t);
        d.file_time = d.file_time || c.time_source == models::TimeSource::FileTime;
    }
    std::cout << "Perangkat di proyek " << args.project << ":\n";
    for (const auto& [name, d] : devices) {
        const auto it = project->camera_offsets_s.find(name);
        const double offset = it == project->camera_offsets_s.end() ? 0.0 : it->second;
        std::cout << std::format("  {}: {} klip, {} s/d {}, selisih {}{}\n", name, d.count, d.first, d.last,
                                 format_clock_offset(offset),
                                 d.file_time ? " (sebagian waktu dari tanggal file, bukan metadata)" : "");
    }
    std::cout << "Urutan klip:\n";
    for (const auto& c : clips->clips) {
        std::cout << std::format("  {}  {}  {}\n", c.recorded_at_corrected.value_or("(tanpa waktu)       "), c.id,
                                 c.device);
    }
    return kExitOk;
}

std::vector<std::string> editor_command(const char* visual, const char* editor) {
    for (const char* value : {visual, editor}) {
        if (value == nullptr) {
            continue;
        }
        std::vector<std::string> argv;
        std::istringstream words{std::string(value)};
        for (std::string w; words >> w;) {
            argv.push_back(w);
        }
        if (!argv.empty()) {
            return argv;
        }
    }
#ifdef _WIN32
    return {"notepad"};
#else
    return {"nano"};
#endif
}

namespace {

std::string clock_text(double seconds) {
    const long s = std::lround(seconds);
    return std::format("{}:{:02}", s / 60, s % 60);  // NOLINT(readability-magic-numbers)
}

void print_plan(const PlanCheck& check) {
    for (const auto& section : check.plan.sections) {
        std::cout << std::format("  {:<12} {:>6}  {} segmen  {}\n", section.id, clock_text(section_duration(section)),
                                 section.segments.size(), section.chapter_title);
    }
    std::cout << std::format("  {:<12} {:>6}  (target {})\n", "total", clock_text(plan_duration(check.plan)),
                             clock_text(check.plan.target_duration_s));
}

bool ask_yes(const std::string& question) {
    if (TC_ISATTY(TC_STDIN_FD) == 0) {
        return false;
    }
    std::cout << question << " [Y/n] " << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        return false;
    }
    return answer.empty() || answer[0] == 'y' || answer[0] == 'Y';
}

}  // namespace

int cmd_plan_edit(const Paths& paths, const PlanEditArgs& args) {
    auto inputs = load_plan_inputs(paths, args.project);
    if (!inputs) {
        print_error(inputs.error());
        return kExitProblem;
    }
    const auto file = inputs->plan_file(paths);
    if (!fs::exists(file)) {
        std::cerr << "Kesalahan: rencana edit " << file.filename().string()
                  << " belum ada. Buat dulu dengan: travelcut run " << args.project << " --to plan\n";
        return kExitProblem;
    }
    bool backed_up = false;
    for (;;) {
        if (!args.check_only) {
            if (!backed_up) {
                std::error_code ec;
                fs::copy_file(file, fs::path(file.string() + ".bak"), fs::copy_options::overwrite_existing, ec);
                backed_up = true;
            }
            auto argv = editor_command(std::getenv("VISUAL"), std::getenv("EDITOR"));  // NOLINT(concurrency-mt-unsafe)
            argv.push_back(file.string());
            std::cout << "Membuka " << file.filename().string() << " dengan " << argv.front()
                      << ". Simpan lalu tutup editor untuk memeriksa rencana.\n";
            ProcessOptions options;
            options.inherit_stdio = true;
            options.timeout = std::chrono::hours(24);  // NOLINT(readability-magic-numbers)
            ReprocProcessRunner process;
            auto edited = process.run(argv, options);
            if (!edited) {
                std::cerr << "Kesalahan: editor \"" << argv.front()
                          << "\" tidak bisa dibuka. Atur variabel EDITOR, misalnya: EDITOR=nano travelcut plan-edit "
                          << args.project << "\n";
                return kExitProblem;
            }
        }
        auto check = check_plan_file(paths, *inputs);
        if (!check) {
            print_error(check.error());
            std::cerr << check.error().detail;
        } else {
            print_plan(*check);
            if (!has_errors(check->issues)) {
                if (!check->issues.empty()) {
                    std::cout << describe_issues(check->issues);
                }
                std::cout << "Rencana edit valid. Lanjutkan dengan: travelcut run " << args.project << "\n";
                return kExitOk;
            }
            std::cerr << "Rencana edit belum valid:\n" << describe_issues(check->issues);
        }
        if (args.check_only || !ask_yes("Buka lagi editor untuk memperbaiki?")) {
            if (backed_up) {
                std::cerr << "Salinan sebelum diedit: " << file.filename().string() << ".bak\n";
            }
            return kExitProblem;
        }
    }
}

}  // namespace tc::cli

namespace tc::cli {

namespace {

constexpr double kMaxMinutesPerEntry = 24.0 * 60.0;

std::string human_bytes(std::uint64_t bytes) {
    const auto b = static_cast<double>(bytes);
    if (b >= 1e9) {                                // NOLINT(readability-magic-numbers)
        return std::format("{:.1f} GB", b / 1e9);  // NOLINT(readability-magic-numbers)
    }
    return std::format("{:.0f} MB", b / 1e6);  // NOLINT(readability-magic-numbers)
}

// Destructive questions default to "no"; without a terminal the answer is "no".
bool confirm(const std::string& question) {
    if (TC_ISATTY(TC_STDIN_FD) == 0) {
        return false;
    }
    std::cout << question << " [y/N] " << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer)) {
        return false;
    }
    return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
}

std::uint64_t folder_size(const fs::path& dir) {
    std::uint64_t total = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_regular_file(ec)) {
            total += it->file_size(ec);
        }
    }
    return total;
}

void print_progress(const BackupProgress& p, const std::string& verb) {
    if (TC_ISATTY(TC_STDERR_FD) == 0 || p.total_bytes == 0) {
        return;
    }
    std::cerr << std::format("\r{} {:5.1f}% {}", verb,
                             100.0 * static_cast<double>(p.done_bytes) / static_cast<double>(p.total_bytes),  // NOLINT
                             p.current.substr(0, 60))                                                         // NOLINT
              << "\x1b[K" << std::flush;
}

void end_progress() {
    if (TC_ISATTY(TC_STDERR_FD) != 0) {
        std::cerr << "\r\x1b[K" << std::flush;
    }
}

// Removes the regenerable folders of a project; returns the bytes freed. Paths are always
// inside work/<project>/, never in a footage folder.
std::uint64_t remove_temporary(const fs::path& project_dir) {
    std::uint64_t freed = 0;
    for (const auto& name : temporary_folders()) {
        const auto dir = project_dir / name;
        std::error_code ec;
        if (fs::is_directory(dir, ec)) {
            freed += folder_size(dir);
            fs::remove_all(dir, ec);
        }
    }
    return freed;
}

}  // namespace

const std::vector<std::pair<std::string, std::string>>& worklog_steps() {
    static const std::vector<std::pair<std::string, std::string>> steps = {
        {"rencana_rekam", "Rencana rekam (brief, shot list)"},
        {"di_lokasi", "Merekam di lokasi"},
        {"malam", "Malam hari: salin, backup, proses"},
        {"klip_scene", "Cek klip & scene"},
        {"rencana_edit", "Rencana edit"},
        {"narasi_musik", "Narasi & musik"},
        {"preview", "Menonton preview & memperbaiki"},
        {"final", "Render final & pemeriksa kualitas"},
        {"publikasi", "Publikasi (thumbnail, judul, upload)"},
        {"sesudah_tayang", "Sesudah tayang (komentar, analitik)"},
        {"lainnya", "Lainnya"}};
    return steps;
}

const std::vector<std::string>& temporary_folders() {
    static const std::vector<std::string> folders = {"render", "proxy", "keyframes", "tmp"};
    return folders;
}

int cmd_status(const Paths& paths, const std::string& project_id, const std::string& status) {
    auto project = load_project(paths, project_id);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    const auto name = [](models::ProjectStatus s) { return nlohmann::json(s).get<std::string>(); };
    if (status.empty()) {
        std::cout << "Status proyek " << project_id << ": " << name(project->status) << "\n";
        return kExitOk;
    }
    const std::array all = {models::ProjectStatus::Planned,   models::ProjectStatus::Recorded,
                            models::ProjectStatus::Edited,    models::ProjectStatus::ReadyToUpload,
                            models::ProjectStatus::Scheduled, models::ProjectStatus::Published};
    const auto* const it = std::ranges::find_if(all, [&](auto s) { return name(s) == status; });
    if (it == all.end()) {
        std::cerr << "Kesalahan: status \"" << status
                  << "\" tidak dikenal. Pilihan: rencana, direkam, diedit, siap_upload, terjadwal, tayang.\n";
        return kExitUsage;
    }
    if (*it == models::ProjectStatus::ReadyToUpload || *it == models::ProjectStatus::Scheduled) {
        // Only a video that passed the quality check of its final render may be uploaded.
        auto report = load_document<models::QualityReport>(
            paths.project_file(project_id, models::DocumentTraits<models::QualityReport>::file_name));
        if (!report || report->preview || report->format != project->format ||
            !quality_report_current(paths, project_id, project->format, false)) {
            std::cerr << "Status " << status
                      << " butuh hasil pemeriksa kualitas terbaru untuk video akhir. Jalankan dulu: travelcut check "
                      << project_id << "\n";
            return kExitProblem;
        }
        if (const auto c = count_findings(report->findings); c.red > 0) {
            std::cerr << "Status " << status << " ditolak: pemeriksa kualitas masih menemukan " << c.red
                      << " temuan merah. Lihat dan perbaiki dengan: travelcut check " << project_id << "\n";
            return kExitProblem;
        }
    }
    project->status = *it;
    if (*it == models::ProjectStatus::Published && !project->upload_date) {
        project->upload_date = today_utc();
    }
    if (auto saved = save_project(paths, *project); !saved) {
        print_error(saved.error());
        return kExitProblem;
    }
    std::cout << "✔ Status proyek " << project_id << " sekarang: " << status << "\n";
    if (*it == models::ProjectStatus::Published) {
        std::cout << "Setelah video aman di YouTube, file sementara bisa dibersihkan: travelcut clean " << project_id
                  << "\n";
    }
    return kExitOk;
}

int cmd_backup(const Paths& paths, const BackupArgs& args) {
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    const auto status_file = paths.project_file(args.project, models::DocumentTraits<models::BackupStatus>::file_name);
    models::BackupStatus status;
    if (auto loaded = load_document<models::BackupStatus>(status_file)) {
        status = std::move(*loaded);
    } else if (loaded.error().code != ErrorCode::NotFound) {
        print_error(loaded.error());
        return kExitProblem;
    }
    auto sources = backup_sources(*project);
    if (!sources) {
        print_error(sources.error());
        return kExitProblem;
    }
    std::uint64_t total = 0;
    for (const auto& s : *sources) {
        total += s.size_bytes;
    }

    if (!args.to.empty()) {
        const fs::path target = fs::path(args.to) / args.project;
        std::cout << std::format("Menyalin {} file ({}) ke {}\n", sources->size(), human_bytes(total), target.string());
        auto result =
            copy_with_checksum(*sources, target, [](const BackupProgress& p) { print_progress(p, "Menyalin"); }, {});
        end_progress();
        if (!result) {
            print_error(result.error());
            return kExitProblem;
        }
        std::cout << std::format("✔ {} file disalin, {} sudah ada dan sama; semua checksum SHA-256 cocok.\n",
                                 result->copied, result->already_ok);
        record_copy(status, std::move(result->copy));
        if (auto saved = save_document(status_file, status); !saved) {
            print_error(saved.error());
            return kExitProblem;
        }
    }

    if (args.verify) {
        bool all_ok = true;
        for (auto& copy : status.copies) {
            std::cout << "Memeriksa " << copy.target_dir << "\n";
            auto checked = verify_copy(copy, [](const BackupProgress& p) { print_progress(p, "Memeriksa"); }, {});
            end_progress();
            if (!checked) {
                print_error(checked.error());
                all_ok = false;
                continue;
            }
            for (const auto& f : checked->missing) {
                std::cerr << "  ✘ hilang: " << f << "\n";
            }
            for (const auto& f : checked->different) {
                std::cerr << "  ✘ isinya berubah: " << f << "\n";
            }
            if (checked->ok()) {
                copy.verified_at = now_iso8601_utc();
                std::cout << "  ✔ " << copy.files.size() << " file cocok\n";
            } else {
                all_ok = false;
            }
        }
        if (auto saved = save_document(status_file, status); !saved) {
            print_error(saved.error());
            return kExitProblem;
        }
        if (!all_ok) {
            std::cerr << "Ada salinan yang rusak atau tidak lengkap. Jalankan backup lagi ke folder itu, atau buat "
                         "salinan di disk lain.\n";
        }
    }

    std::cout << std::format("Footage proyek {}: {} file, {}\n", args.project, sources->size(), human_bytes(total));
    if (status.copies.empty()) {
        std::cout << "Belum ada salinan cadangan.\n";
    }
    for (const auto& copy : status.copies) {
        std::error_code ec;
        const bool reachable = fs::is_directory(copy.target_dir, ec);
        std::cout << std::format("  - {} ({} file, dibuat {}, diperiksa {}){}\n", copy.target_dir, copy.files.size(),
                                 copy.created_at.substr(0, 10),
                                 copy.verified_at ? copy.verified_at->substr(0, 10) : std::string("belum"),
                                 reachable ? "" : " — disk tidak tersambung");
    }
    for (const auto& w : backup_warnings(status, *sources)) {
        std::cout << "  ! " << w << "\n";
    }
    return kExitOk;
}

int cmd_worklog(const Paths& paths, const WorklogArgs& args) {
    if (auto project = load_project(paths, args.project); !project) {
        print_error(project.error());
        return kExitProblem;
    }
    const auto file = paths.project_file(args.project, models::DocumentTraits<models::WorkLog>::file_name);
    models::WorkLog log;
    if (auto loaded = load_document<models::WorkLog>(file)) {
        log = std::move(*loaded);
    } else if (loaded.error().code != ErrorCode::NotFound) {
        print_error(loaded.error());
        return kExitProblem;
    }
    const auto& steps = worklog_steps();
    if (!args.step.empty()) {
        if (std::ranges::none_of(steps, [&](const auto& s) { return s.first == args.step; })) {
            std::string names;
            for (const auto& s : steps) {
                names += (names.empty() ? "" : ", ") + s.first;
            }
            std::cerr << "Kesalahan: langkah \"" << args.step << "\" tidak dikenal. Pilihan: " << names << ".\n";
            return kExitUsage;
        }
        if (args.minutes <= 0.0 || args.minutes > kMaxMinutesPerEntry) {
            std::cerr << "Kesalahan: menit harus lebih dari 0 dan paling banyak 1440 (24 jam).\n";
            return kExitUsage;
        }
        const std::string date = args.date.empty() ? today_utc() : args.date;
        if (date.size() != 10 || date[4] != '-' || date[7] != '-') {  // NOLINT(readability-magic-numbers)
            std::cerr << "Kesalahan: tanggal harus berbentuk YYYY-MM-DD, misalnya 2026-07-20.\n";
            return kExitUsage;
        }
        log.manual.push_back({args.step, args.minutes, date, args.note});
        if (auto saved = save_document(file, log); !saved) {
            print_error(saved.error());
            return kExitProblem;
        }
        std::cout << std::format("✔ {:.0f} menit untuk {} dicatat.\n", args.minutes, args.step);
    }

    std::map<std::string, double> manual;
    double manual_total = 0.0;
    for (const auto& m : log.manual) {
        manual[m.step] += m.minutes;
        manual_total += m.minutes;
    }
    std::cout << "Kerja manual (menit):\n";
    if (manual.empty()) {
        std::cout << "  belum ada. Catat dengan: travelcut worklog " << args.project << " <langkah> <menit>\n";
    }
    for (const auto& [id, label] : steps) {
        if (const auto it = manual.find(id); it != manual.end()) {
            std::cout << std::format("  {:<16} {:>6.0f}  {}\n", id, it->second, label);
        }
    }
    if (manual_total > 0.0) {
        std::cout << std::format("  {:<16} {:>6.0f}  ({:.1f} jam)\n", "total", manual_total,
                                 manual_total / 60.0);  // NOLINT(readability-magic-numbers)
    }
    std::map<std::string, double> machine;
    for (const auto& r : log.stage_runs) {
        machine[r.stage] += r.duration_s;
    }
    if (!machine.empty()) {
        std::cout << "Waktu proses mesin (menit):\n";
        for (const auto& [stage, seconds] : machine) {
            std::cout << std::format("  {:<16} {:>6.1f}\n", stage, seconds / 60.0);  // NOLINT
        }
    }
    return kExitOk;
}

int cmd_clean(const Paths& paths, const CleanArgs& args) {
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    if (project->status != models::ProjectStatus::Published && !args.force) {
        std::cerr << "Proyek " << args.project
                  << " belum berstatus tayang. File sementara dan proxy masih dipakai untuk render ulang dan "
                     "preview. Tambahkan --paksa jika tetap ingin membersihkan.\n";
        return kExitProblem;
    }
    const auto dir = paths.project_dir(args.project);
    std::uint64_t total = 0;
    std::cout << "Yang akan dihapus (semuanya bisa dibuat ulang; footage asli tidak disentuh):\n";
    for (const auto& name : temporary_folders()) {
        std::error_code ec;
        if (fs::is_directory(dir / name, ec)) {
            const auto size = folder_size(dir / name);
            total += size;
            std::cout << std::format("  {:<10} {}\n", name + "/", human_bytes(size));
        }
    }
    if (total == 0) {
        std::cout << "  (tidak ada)\n";
        return kExitOk;
    }
    if (!args.yes && !confirm(std::format("Hapus {}?", human_bytes(total)))) {
        std::cout << "Tidak ada yang dihapus. (Tambahkan --ya untuk tanpa pertanyaan.)\n";
        return kExitProblem;
    }
    std::cout << "✔ " << human_bytes(remove_temporary(dir)) << " dibebaskan.\n";
    return kExitOk;
}

int cmd_archive(const Paths& paths, const ArchiveArgs& args) {
    if (auto valid = validate_project_id(args.project); !valid) {
        print_error(valid.error());
        return kExitUsage;
    }
    const auto active = paths.project_dir(args.project);
    const auto archived = paths.archive_dir() / args.project;
    std::error_code ec;
    if (args.restore) {
        if (!fs::is_directory(archived, ec)) {
            std::cerr << "Kesalahan: proyek " << args.project << " tidak ada di arsip " << paths.archive_dir().string()
                      << ".\n";
            return kExitProblem;
        }
        if (fs::exists(active, ec)) {
            std::cerr << "Kesalahan: proyek " << args.project << " sudah ada di folder kerja.\n";
            return kExitProblem;
        }
        fs::rename(archived, active, ec);
        if (ec) {
            std::cerr << "Kesalahan: proyek tidak bisa dipindahkan kembali: " << ec.message() << "\n";
            return kExitProblem;
        }
        std::cout << "✔ Proyek " << args.project << " kembali ke folder kerja. Lanjutkan dengan: travelcut run "
                  << args.project << "\n";
        return kExitOk;
    }
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    if (project->status != models::ProjectStatus::Published && !args.force) {
        std::cerr << "Proyek " << args.project
                  << " belum berstatus tayang. Arsipkan proyek yang sudah selesai saja, atau tambahkan --paksa.\n";
        return kExitProblem;
    }
    if (fs::exists(archived, ec)) {
        std::cerr << "Kesalahan: arsip " << archived.string() << " sudah ada.\n";
        return kExitProblem;
    }
    auto backup = load_document<models::BackupStatus>(
        paths.project_file(args.project, models::DocumentTraits<models::BackupStatus>::file_name));
    if (!backup || backup->copies.empty()) {
        std::cout << "! Footage proyek ini belum punya salinan cadangan. Arsip hanya berisi hasil kerja, bukan "
                     "footage; buat backup dulu dengan: travelcut backup "
                  << args.project << " --to <folder>\n";
    }
    std::cout << "Arsip: file sementara dan proxy dihapus, lalu folder proyek (rencana, subtitle, video hasil, "
                 "thumbnail, log) dipindah ke "
              << archived.string() << ". Footage asli tidak disentuh.\n";
    if (!args.yes && !confirm("Arsipkan proyek " + args.project + "?")) {
        std::cout << "Tidak ada yang diubah. (Tambahkan --ya untuk tanpa pertanyaan.)\n";
        return kExitProblem;
    }
    const auto freed = remove_temporary(active);
    fs::create_directories(paths.archive_dir(), ec);
    fs::rename(active, archived, ec);
    if (ec) {
        std::cerr << "Kesalahan: folder proyek tidak bisa dipindah ke arsip: " << ec.message() << "\n";
        return kExitProblem;
    }
    std::cout << "✔ Diarsipkan (" << human_bytes(freed)
              << " file sementara dibebaskan). Kembalikan dengan: " << "travelcut archive " << args.project
              << " --pulihkan\n";
    return kExitOk;
}

}  // namespace tc::cli
