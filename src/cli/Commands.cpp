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
#define TC_STDIN_FD 0
#else
#include <unistd.h>
#define TC_ISATTY(fd) isatty(fd)
#define TC_STDERR_FD STDERR_FILENO
#define TC_STDIN_FD STDIN_FILENO
#endif

#include "core/ClipOrder.hpp"
#include "core/Document.hpp"
#include "core/Logging.hpp"
#include "core/ProjectStore.hpp"
#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SpeechEngine.hpp"
#include "services/SystemProbe.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/AnalyzeStage.hpp"
#include "stages/IngestStage.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PlanStage.hpp"
#include "stages/RenderStage.hpp"
#include "stages/StageRunner.hpp"
#include "stages/TranscribeStage.hpp"

namespace fs = std::filesystem;

namespace tc::cli {

namespace {

constexpr int kExitOk = 0;
constexpr int kExitProblem = 1;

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
                                                 GpuScheduler& gpu, const RenderOptions& render) {
    std::vector<std::unique_ptr<IStage>> stages;
    stages.push_back(std::make_unique<IngestStage>(process, system));
    const fs::path model = paths.models_dir() / config.whisper.model;
    stages.push_back(std::make_unique<TranscribeStage>(process, [model] { return make_whisper_engine(model); }, &gpu));
    stages.push_back(
        std::make_unique<AnalyzeStage>(process, [&llm](std::string_view task) { return llm.for_task(task); }));
    stages.push_back(std::make_unique<PlanStage>([&llm](std::string_view task) { return llm.for_task(task); }));
    stages.push_back(std::make_unique<MusicStage>(process, render.format));
    stages.push_back(std::make_unique<RenderStage>(process, system, &gpu, render));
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
    return {"ingest", "transcribe", "analyze", "plan", "music", "render"};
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
    StageRunner runner(make_stages(process, system, paths, config, llm, gpu, render));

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
