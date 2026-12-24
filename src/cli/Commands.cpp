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

#include "app/ContentCalendar.hpp"
#include "app/MusicBank.hpp"
#include "app/NarrationService.hpp"
#include "app/Pipeline.hpp"
#include "app/Projects.hpp"
#include "app/ShotJobs.hpp"
#include "core/Backup.hpp"
#include "core/Brand.hpp"
#include "core/Calendar.hpp"
#include "core/ClipOrder.hpp"
#include "core/ColorMatch.hpp"
#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "core/Logging.hpp"
#include "core/MusicCatalog.hpp"
#include "core/Narration.hpp"
#include "core/ProjectStore.hpp"
#include "core/QualityChecker.hpp"
#include "core/QualityStandard.hpp"
#include "core/Schema.hpp"
#include "core/ShotEvaluation.hpp"
#include "core/TimeUtil.hpp"
#include "core/WorkTime.hpp"
#include "core/Yaml.hpp"
#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SpeechEngine.hpp"
#include "services/SystemProbe.hpp"
#include "services/llm/LlmCall.hpp"
#include "services/llm/ManualTasks.hpp"
#include "stages/AnalyzeStage.hpp"
#include "stages/IngestStage.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PlanStage.hpp"
#include "stages/PublishStages.hpp"
#include "stages/QualityStage.hpp"
#include "stages/RenderStage.hpp"
#include "stages/ShotStages.hpp"
#include "stages/StageRunner.hpp"
#include "stages/TranscribeStage.hpp"

namespace fs = std::filesystem;

namespace tc::cli {

namespace {

constexpr int kExitOk = 0;
constexpr int kExitProblem = 1;
constexpr int kExitUsage = 2;
constexpr int kExitWaiting = 3;  // paste mode: the pipeline waits for Claude's answer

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

// Paste mode: what to do now that a Claude task waits (the error's detail is the package file).
void print_waiting(const std::string& project, const Error& error) {
    const fs::path package(error.detail);
    std::string key = package.filename().string();
    if (const auto dot = key.find(".prompt.md"); dot != std::string::npos) {
        key.resize(dot);
    }
    std::cout << "\n⏸ Menunggu jawaban Claude untuk tugas " << key << ".\n"
              << "  1. Salin paket prompt ke chat Claude: travelcut answer " << project << " " << key << " --prompt\n"
              << "     (atau buka " << package.string() << ")\n"
              << "  2. Simpan seluruh jawaban Claude ke file, lalu: travelcut answer " << project << " " << key
              << " jawaban.txt\n"
              << "     Atau pakai model lokal saja: travelcut answer " << project << " " << key << " --lewati\n"
              << "  3. Lanjutkan: travelcut run " << project << "\n"
              << "Di browser: halaman Pipeline proyek ini, kartu \"Menunggu jawaban Claude\".\n";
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

// Runs `work` with a stop token that Ctrl+C requests.
template <class Work>
auto with_interrupt(const Work& work) {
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
    auto result = work(stop.get_token());
    watcher.request_stop();
    (void)std::signal(SIGINT, previous);
    return result;
}

constexpr std::string_view kExampleBrief =
    R"(# Contoh brief trip (data fiktif). Simpan sebagai brief.yaml, ubah isinya, lalu:
#   travelcut shotlist <proyek> --brief brief.yaml
destination: Pantai Contoh Fiktif
start_date: "2026-07-10"     # TTTT-BB-HH, hari pertama trip
days: 3
trip_type: syuting_penuh     # atau "santai" (shot list pendek untuk Shorts)
members:                     # nama tidak dikirim ke AI, hanya peran dan umur
  - {name: Ayah Contoh, role: Ayah, age: 38}
  - {name: Kakak Contoh, role: Kakak, age: 9}
activities: [main pasir, snorkeling, makan seafood]
equipment: [HP, action cam]
location_notes: "Tiket masuk Rp15.000 per orang (dari papan di loket)."
# subtypes: [pasir_putih]    # opsional; kosong = dipilih dari kata kunci di atas
# utc_offset_h: 7            # 7 WIB, 8 WITA, 9 WIT
)";

}  // namespace

std::string_view example_brief_yaml() {
    return kExampleBrief;
}

std::vector<std::string> pipeline_stage_names() {
    return tc::pipeline_stage_names();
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
    options.extra_formats = args.extra_formats;
    for (const auto& id : args.extra_formats) {
        if (auto format = load_format(paths, id); !format) {
            print_error(format.error());
            return kExitProblem;
        }
    }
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
    const auto started = std::chrono::steady_clock::now();
    auto summary = tc::run_pipeline(
        paths, config, PipelineRequest{args.project, options, render}, *log,
        [&printer](const StageProgress& p) { printer(p); }, stop.get_token());
    printer.end_line();
    watcher.request_stop();
    (void)std::signal(SIGINT, previous);

    if (!summary) {
        if (summary.error().code == ErrorCode::AwaitingAnswer) {
            print_waiting(args.project, summary.error());
            return kExitWaiting;
        }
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
    auto lock = lock_project(paths, args.project);
    if (!lock) {
        print_error(lock.error());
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
    const auto output = args.format.empty() ? project->format : args.format;
    auto report = load_document<models::QualityReport>(paths.project_file(
        args.project,
        models::output_file_name(models::DocumentTraits<models::QualityReport>::file_name, output, project->format)));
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
    auto inputs = load_plan_inputs(paths, args.project, args.format);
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

const std::vector<std::string>& temporary_folders() {
    static const std::vector<std::string> folders = {"render", "proxy", "keyframes", "tmp"};
    return folders;
}

int cmd_status(const Paths& paths, const std::string& project_id, const std::string& status, const std::string& date) {
    auto project = load_project(paths, project_id);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    if (status.empty()) {
        std::cout << "Status proyek " << project_id << ": " << nlohmann::json(project->status).get<std::string>()
                  << "\n";
        return kExitOk;
    }
    const auto parsed = parse_project_status(status);
    if (!parsed) {
        print_error(parsed.error());
        return kExitUsage;
    }
    auto changed = change_project_status(paths, project_id, *parsed,
                                         date.empty() ? std::nullopt : std::optional<std::string>(date));
    if (!changed) {
        print_error(changed.error());
        return kExitProblem;
    }
    std::cout << "✔ Status proyek " << project_id << " sekarang: " << status;
    if (const auto& upload = changed->upload_date;
        upload && (*parsed == models::ProjectStatus::Scheduled || !date.empty())) {
        std::cout << " (tayang " << day_label(*upload) << ")";
    }
    std::cout << "\n";
    if (*parsed == models::ProjectStatus::Published) {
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
    auto log = load_work_log(paths, args.project);
    if (!log) {
        print_error(log.error());
        return kExitProblem;
    }
    const auto& steps = work_steps();
    if (!args.step.empty()) {
        const models::ManualWork entry{args.step, args.minutes, args.date.empty() ? today_local() : args.date,
                                       args.note, models::WorkSource::Manual};
        auto added = add_manual_work(paths, args.project, entry);
        if (!added) {
            print_error(added.error());
            return added.error().code == ErrorCode::InvalidArgument ? kExitUsage : kExitProblem;
        }
        log = std::move(added);
        std::cout << std::format("✔ {:.0f} menit untuk {} dicatat.\n", args.minutes, args.step);
    }

    const auto summary = summarize_work(*load_project(paths, args.project), *log);
    std::cout << "Kerja manual (menit):\n";
    if (summary.steps.empty()) {
        std::cout << "  belum ada. Catat dengan: travelcut worklog " << args.project << " <langkah> <menit>\n";
    }
    for (const auto& [id, label] : steps) {
        if (const auto it = summary.steps.find(id); it != summary.steps.end()) {
            std::cout << std::format("  {:<16} {:>6.0f}  {}\n", id, it->second, label);
        }
    }
    if (summary.manual_min > 0.0) {
        std::cout << std::format("  {:<16} {:>6.0f}  ({:.1f} jam", "total", summary.manual_min,
                                 summary.manual_min / 60.0);  // NOLINT(readability-magic-numbers)
        if (summary.auto_min > 0.0) {
            std::cout << std::format(", {:.0f} menit dicatat otomatis dari web", summary.auto_min);
        }
        std::cout << ")\n";
    }
    std::map<std::string, double> machine;
    for (const auto& r : log->stage_runs) {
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

int cmd_schedule(const Paths& paths, const ScheduleArgs& args) {
    nlohmann::json changes = nlohmann::json::object();
    if (!args.trip_start.empty()) {
        changes["trip_start"] = args.trip_start;
    }
    if (!args.trip_end.empty()) {
        changes["trip_end"] = args.trip_end;
    }
    if (!args.upload.empty()) {
        changes["upload_date"] = args.upload == "kosong" ? nlohmann::json(nullptr) : nlohmann::json(args.upload);
    }
    if (!args.trip_type.empty()) {
        changes["trip_type"] = args.trip_type;
    }
    auto project =
        changes.empty() ? load_project(paths, args.project) : change_project_plan(paths, args.project, changes);
    if (!project) {
        print_error(project.error());
        return project.error().code == ErrorCode::InvalidArgument ? kExitUsage : kExitProblem;
    }
    if (!changes.empty()) {
        std::cout << "✔ Jadwal proyek " << args.project << " disimpan.\n";
    }
    const auto label = [](const std::optional<std::string>& d) {
        return d ? day_label(*d) : std::string("(belum diisi)");
    };
    std::cout << std::format(
        "Proyek {} ({})\n  Tipe trip     : {}\n  Trip mulai    : {}\n  Trip selesai  : {}\n"
        "  Tanggal tayang: {}\n  Status        : {}\n",
        project->name, project->id,
        project->trip_type == models::TripType::Casual ? "santai (Shorts saja)" : "syuting penuh",
        label(project->trip_start), label(project->trip_end), label(project->upload_date),
        nlohmann::json(project->status).get<std::string>());
    return kExitOk;
}

int cmd_calendar(const Paths& paths, const Config& config, const CalendarArgs& args) {
    auto view = load_calendar(paths, config.calendar, today_local(), args.month);
    if (!view) {
        print_error(view.error());
        return view.error().code == ErrorCode::InvalidArgument ? kExitUsage : kExitProblem;
    }
    if (args.json) {
        nlohmann::json out = *view;
        out["work"] = load_work_overview(paths, config.calendar);
        std::cout << out.dump(2) << "\n";
        return kExitOk;
    }
    const auto& r = view->rhythm;
    std::cout << std::format("Kalender {} (hari ini {})\n\n", view->month, day_label(view->today));
    std::cout << std::format("Bank video: {} siap tayang (patokan {})\n", view->bank.count, view->bank.min);
    for (const auto& v : view->bank.videos) {
        std::cout << std::format("  - {} ({}){}\n", v.name, v.project,
                                 v.upload_date ? ", tayang " + day_label(*v.upload_date) : "");
    }
    if (r.next_slot) {
        std::cout << std::format("Slot tayang berikutnya: {} ({}{})\n", day_label(r.next_slot->date),
                                 r.next_slot->state, r.next_slot->project ? ": " + *r.next_slot->project : "");
    }
    std::cout << std::format(
        "Ritme: 1 video panjang tiap {} hari, {} Shorts per siklus. Tahun ini {} video tayang "
        "(target setahun {}).\n",
        r.cycle_days, r.shorts_per_cycle, r.published_this_year, r.yearly_target);
    std::cout << "\nAgenda bulan ini:\n";
    if (view->events.empty() && view->slots.empty()) {
        std::cout << "  (kosong)\n";
    }
    for (const auto& slot : view->slots) {
        std::cout << std::format("  {}  slot tayang: {}{}\n", slot.date, slot.state,
                                 slot.project ? " (" + *slot.project + ")" : "");
    }
    for (const auto& e : view->events) {
        std::cout << std::format("  {}{}  {}: {} ({})\n", e.date, e.end ? " s.d. " + *e.end : "", e.kind, e.name,
                                 e.detail);
    }
    if (!view->notes.empty()) {
        std::cout << "\nPengingat:\n";
        for (const auto& n : view->notes) {
            std::cout << "  • " << n.message << "\n";
        }
    }
    const auto work = load_work_overview(paths, config.calendar);
    if (work.avg_hours) {
        std::cout << std::format(
            "\nRata-rata kerja manual: {:.1f} jam per video ({} video tayang; target {:.0f} jam)\n", *work.avg_hours,
            work.counted, work.target_hours);
    }
    return kExitOk;
}

int cmd_review(const Paths& paths, const Config& config, const ReviewArgs& args) {
    const auto today = today_local();
    if (!args.fun.empty()) {
        ReviewAnswers answers;
        if (args.fun == "ya") {
            answers.still_fun = models::FunAnswer::Yes;
        } else if (args.fun == "lumayan") {
            answers.still_fun = models::FunAnswer::Somewhat;
        } else if (args.fun == "tidak") {
            answers.still_fun = models::FunAnswer::No;
        } else {
            std::cerr << "Kesalahan: --seru harus ya, lumayan, atau tidak.\n";
            return kExitUsage;
        }
        answers.keep = args.keep;
        answers.change = args.change;
        answers.notes = args.notes;
        auto saved = save_review(paths, config.calendar, answers, today);
        if (!saved) {
            print_error(saved.error());
            return kExitProblem;
        }
        std::cout << "✔ Evaluasi " << saved->period_start << " s.d. " << saved->period_end << " disimpan.\n";
        if (saved->still_fun != models::FunAnswer::Yes) {
            std::cout << "Terima kasih sudah jujur. Coba kurangi target ritme di Pengaturan atau ganti satu trip "
                         "syuting penuh menjadi trip santai.\n";
        }
        return kExitOk;
    }
    auto period = current_review_period(paths, config.calendar, today);
    auto list = load_reviews(paths);
    if (!period || !list) {
        print_error(!period ? period.error() : list.error());
        return kExitProblem;
    }
    const auto& st = period->stats;
    std::cout << std::format("Evaluasi 3 bulanan: periode {} s.d. {}{}\n", period->start, period->end,
                             period->due ? " (sudah waktunya)" : "");
    std::cout << std::format(
        "  Video tayang      : {}\n  Slot tayang       : {} dari {} terpenuhi\n"
        "  Kerja manual      : {:.1f} jam\n  Trip              : {} syuting penuh, {} santai\n",
        st.published, st.slots_met, st.slots_total, st.manual_hours, st.trips_full, st.trips_casual);
    if (st.avg_hours_per_video) {
        std::cout << std::format("  Rata-rata per video: {:.1f} jam\n", *st.avg_hours_per_video);
    }
    std::cout << "Simpan jawaban keluarga dengan: travelcut review --seru ya|lumayan|tidak --pertahankan \"...\" "
                 "--ubah \"...\"\n";
    if (!list->reviews.empty()) {
        std::cout << "\nEvaluasi sebelumnya:\n";
        for (const auto& r : list->reviews) {
            std::cout << std::format("  {} s.d. {}: masih seru? {}{}\n", r.period_start, r.period_end,
                                     nlohmann::json(r.still_fun).get<std::string>(),
                                     r.change.empty() ? "" : "; ubah: " + r.change);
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

namespace tc::cli {

int cmd_shotlist(const Paths& paths, const Config& config, const ShotListArgs& args, bool verbose) {
    if (args.example) {
        std::cout << kExampleBrief;
        return kExitOk;
    }
    if (args.project.empty()) {
        std::cerr << "Kesalahan: sebutkan ID proyek, misalnya: travelcut shotlist pantai-juli\n";
        return kExitUsage;
    }
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    if (!args.brief_file.empty()) {
        auto text = read_text_file(args.brief_file);
        if (!text) {
            print_error(text.error());
            return kExitProblem;
        }
        auto doc = yaml_to_json(*text, args.brief_file);  // JSON is valid YAML too
        if (!doc) {
            print_error(doc.error());
            return kExitProblem;
        }
        (*doc)["schema_version"] = models::DocumentTraits<models::Brief>::version;
        if (doc->is_object() && !doc->contains("trip_type")) {
            (*doc)["trip_type"] = project->trip_type;  // chosen with travelcut new --santai
        }
        if (auto valid = SchemaRegistry::builtin().validate("brief", *doc, args.brief_file); !valid) {
            print_error(valid.error());
            return kExitProblem;
        }
        if (auto saved = save_brief(paths, args.project, doc->get<models::Brief>()); !saved) {
            print_error(saved.error());
            return kExitProblem;
        }
        std::cout << "Brief disimpan.\n";
    }
    auto brief = load_brief(paths, args.project);
    if (!brief) {
        print_error(brief.error());
        return kExitProblem;
    }
    auto existing = load_document<models::ShotList>(paths.project_file(args.project, "shotlist.json"));
    const bool current = existing && existing->brief_hash == brief_hash(*brief);
    if (args.show && !existing) {
        print_error(existing.error().code == ErrorCode::NotFound ? load_shot_list(paths, args.project).error()
                                                                 : existing.error());
        return kExitProblem;
    }
    if (!args.show && (!current || args.again)) {
        auto log = project_logger(paths, args.project);
        log->set_level(verbose ? spdlog::level::debug : spdlog::level::info);
        ProgressPrinter printer;
        auto done = with_interrupt([&](const std::stop_token& stop) {
            return run_shot_job(
                paths, config, {args.project, kShotListJob, !args.no_ai, false}, *log,
                [&printer](const StageProgress& p) { printer(p); }, stop);
        });
        printer.end_line();
        if (!done) {
            print_error(done.error());
            return kExitProblem;
        }
    } else if (!args.show) {
        std::cout << "Brief belum berubah, jadi shot list yang tersimpan ditampilkan. Pakai --ulang untuk membuat "
                     "ulang.\n\n";
    }
    auto list = load_shot_list(paths, args.project);
    if (!list) {
        print_error(list.error());
        return kExitProblem;
    }
    std::cout << shot_list_markdown(*list, *brief);
    if (!args.show) {
        std::cout << "\nShot list tersimpan di " << paths.project_file(args.project, "shotlist.json").string()
                  << ".\nBuka halaman Rencana Rekam di HP untuk mode Di Lokasi, atau simpan teks ini: travelcut "
                     "shotlist "
                  << args.project << " --tampil > shotlist.md\n";
    }
    return kExitOk;
}

int cmd_gaps(const Paths& paths, const Config& config, const GapsArgs& args, bool verbose) {
    auto project = load_project(paths, args.project);
    if (!project) {
        print_error(project.error());
        return kExitProblem;
    }
    auto log = project_logger(paths, args.project);
    log->set_level(verbose ? spdlog::level::debug : spdlog::level::info);
    ProgressPrinter printer;
    auto done = with_interrupt([&](const std::stop_token& stop) {
        return run_shot_job(
            paths, config, {args.project, kGapJob, !args.no_ai, false}, *log,
            [&printer](const StageProgress& p) { printer(p); }, stop);
    });
    printer.end_line();
    if (!done) {
        print_error(done.error());
        return kExitProblem;
    }
    if (args.json) {
        auto report = load_document<models::GapReport>(paths.project_file(args.project, "gap_report.json"));
        if (!report) {
            print_error(report.error());
            return kExitProblem;
        }
        std::cout << nlohmann::json(*report).dump(2) << "\n";
        return kExitOk;
    }
    auto text = read_text_file(paths.project_file(args.project, std::string(kGapReportMd)));
    if (!text) {
        print_error(text.error());
        return kExitProblem;
    }
    std::cout << *text;
    return kExitOk;
}

namespace {

std::vector<std::string> split_list(const std::string& text) {
    std::vector<std::string> out;
    std::string item;
    for (const char c : text + ",") {
        if (c == ',') {
            while (!item.empty() && item.back() == ' ') {
                item.pop_back();
            }
            if (!item.empty()) {
                out.push_back(item);
            }
            item.clear();
        } else if (c != ' ' || !item.empty()) {
            item += c;
        }
    }
    return out;
}

std::string mood_names(const Config& config, const std::vector<std::string>& ids) {
    std::string out;
    for (const auto& id : ids) {
        const auto m = std::ranges::find(config.music.moods, id, &MusicMood::id);
        out += (out.empty() ? "" : ", ") + (m == config.music.moods.end() ? id : m->label);
    }
    return out.empty() ? std::string("(belum ada)") : out;
}

int print_music_list(const Paths& paths, const Config& config, bool as_json) {
    auto library = load_music_library(paths);
    if (!library) {
        print_error(library.error());
        return kExitProblem;
    }
    models::MusicHistory history;
    if (auto loaded = load_document<models::MusicHistory>(paths.music_history_file())) {
        history = std::move(*loaded);
    }
    const auto stock = music_stock(paths, *library, history, config.music);
    if (as_json) {
        nlohmann::json out = *library;
        for (auto& t : out["tracks"]) {
            const auto it = std::ranges::find(library->tracks, t["id"].get<std::string>(), &models::MusicTrack::id);
            const auto license = check_license(paths, *it);
            t["usable"] = track_usable(paths, *it);
            t["license_missing"] = license.missing;
            t["license_warnings"] = license.warnings;
        }
        std::cout << out.dump(2) << "\n";
        return kExitOk;
    }
    if (library->tracks.empty()) {
        std::cout << "Bank Musik masih kosong. Taruh lagu (MP3, WAV, M4A, ...) di "
                  << (paths.music_dir() / "inbox").string() << "\nlalu jalankan: travelcut music import\n";
        return kExitOk;
    }
    std::cout << std::format("Bank Musik: {} lagu siap dipakai, {} lisensinya belum lengkap.\n\n", stock.usable,
                             stock.incomplete);
    for (std::size_t i = 0; i < library->tracks.size(); ++i) {
        const auto& t = library->tracks[i];
        const auto license = check_license(paths, t);
        std::cout << std::format("{} {} — {}\n", license.complete() ? "✔" : "✖", t.id, t.title);
        std::cout << std::format("    mood: {}; {}; {:.0f} detik; dipakai {} kali\n", mood_names(config, t.moods),
                                 t.bpm ? std::format("{:.0f} BPM", *t.bpm) : std::string("tempo tidak tetap"),
                                 t.duration_s, stock.usage[i].uses);
        if (!license.complete()) {
            std::cout << "    belum bisa dipakai, lengkapi: ";
            for (std::size_t k = 0; k < license.missing.size(); ++k) {
                std::cout << (k == 0 ? "" : ", ") << license.missing[k];
            }
            std::cout << "\n";
        }
        for (const auto& w : license.warnings) {
            std::cout << "    ⚠ " << w << "\n";
        }
    }
    std::cout << "\nStok per mood (patokan " << config.music.min_tracks_per_mood << " lagu):\n";
    for (const auto& m : stock.moods) {
        std::cout << std::format("  {:<22} {} lagu{}\n", m.label, m.usable,
                                 m.short_by > 0 ? std::format(" (kurang {})", m.short_by) : std::string());
    }
    return kExitOk;
}

}  // namespace

int cmd_music(const Paths& paths, const Config& config, const MusicArgs& args, bool verbose) {
    if (verbose) {
        spdlog::set_level(spdlog::level::debug);
    }
    const auto need_track = [&]() {
        if (args.track.empty()) {
            std::cerr << "Kesalahan: sebutkan id lagu, misalnya: travelcut music " << args.action
                      << " ombak-pagi (lihat travelcut music list).\n";
            return false;
        }
        return true;
    };
    if (args.action == "list") {
        return print_music_list(paths, config, args.json);
    }
    if (args.action == "import") {
        ReprocProcessRunner process;
        CprHttpClient http;
        LlmRouter llm(config, http);
        MusicBankDeps deps{process, args.no_ai ? LlmProviderFactory{} : LlmProviderFactory([&llm](std::string_view t) {
                               return llm.for_task(t);
                           })};
        ProgressPrinter printer;
        auto report = with_interrupt([&](const std::stop_token& stop) {
            return import_music(paths, config, deps, [&](const StageProgress& p) { printer(p); }, stop);
        });
        printer.end_line();
        if (!report) {
            print_error(report.error());
            return kExitProblem;
        }
        std::cout << "✔ " << report->summary() << "\n";
        for (const auto& id : report->added) {
            std::cout << "  + " << id << "\n";
        }
        for (const auto& f : report->failed) {
            std::cout << "  ✖ " << f.file << ": " << f.reason << "\n";
        }
        if (!report->ai_problems.empty()) {
            std::cout << "Mood sebagian lagu diambil dari pengukuran saja (AI belum bisa dipakai: "
                      << report->ai_problems.front() << ").\n";
        }
        if (!report->added.empty()) {
            std::cout << "Berikutnya: lengkapi lisensi tiap lagu, misalnya\n  travelcut music license "
                      << report->added.front()
                      << " --sumber youtube_audio_library --lisensi \"YouTube Audio Library\" --url https://... "
                         "--bukti tangkapan-layar.png --kredit \"...\"\n";
        }
        return report->failed.empty() ? kExitOk : kExitProblem;
    }
    if (args.action == "edit" || args.action == "license") {
        if (!need_track()) {
            return kExitUsage;
        }
        nlohmann::json changes = nlohmann::json::object();
        const auto put = [&](const char* key, const std::optional<std::string>& v) {
            if (v) {
                changes[key] = *v;
            }
        };
        put("title", args.title);
        put("artist", args.artist);
        if (args.moods) {
            changes["moods"] = split_list(*args.moods);
        }
        if (args.story_parts) {
            changes["story_parts"] = split_list(*args.story_parts);
        }
        if (args.vocal) {
            if (*args.vocal == "ya") {
                changes["vocal"] = true;
            } else if (*args.vocal == "tidak") {
                changes["vocal"] = false;
            } else if (*args.vocal == "otomatis") {
                changes["vocal"] = nullptr;
            } else {
                std::cerr << "Kesalahan: --vokal harus ya, tidak, atau otomatis.\n";
                return kExitUsage;
            }
        }
        put("source", args.source);
        put("source_name", args.source_name);
        put("license", args.license);
        put("source_url", args.url);
        put("credit", args.credit);
        if (changes.empty() && !args.proof) {
            std::cerr << "Kesalahan: tidak ada yang diubah. Lihat: travelcut music " << args.action << " --help\n";
            return kExitUsage;
        }
        if (!changes.empty()) {
            if (auto updated = update_track(paths, config, args.track, changes); !updated) {
                print_error(updated.error());
                return updated.error().code == ErrorCode::InvalidArgument ? kExitUsage : kExitProblem;
            }
        }
        if (args.proof) {
            if (auto copied = copy_proof(paths, args.track, *args.proof); !copied) {
                print_error(copied.error());
                return kExitProblem;
            }
        }
        auto library = load_music_library(paths);
        const auto it = library ? std::ranges::find(library->tracks, args.track, &models::MusicTrack::id)
                                : std::vector<models::MusicTrack>::iterator{};
        if (!library || it == library->tracks.end()) {
            return kExitProblem;
        }
        const auto license = check_license(paths, *it);
        std::cout << "✔ Lagu " << it->id << " diperbarui.\n";
        if (license.complete()) {
            std::cout << "Lisensi lengkap: lagu ini bisa dipakai tahap music dan render.\n";
        } else {
            std::cout << "Belum bisa dipakai. Yang masih kurang: ";
            for (std::size_t k = 0; k < license.missing.size(); ++k) {
                std::cout << (k == 0 ? "" : ", ") << license.missing[k];
            }
            std::cout << "\n";
        }
        for (const auto& w : license.warnings) {
            std::cout << "⚠ " << w << "\n";
        }
        return kExitOk;
    }
    if (args.action == "label") {
        if (!need_track()) {
            return kExitUsage;
        }
        CprHttpClient http;
        LlmRouter llm(config, http);
        auto track = with_interrupt([&](const std::stop_token& stop) {
            return retag_track(paths, config, [&llm](std::string_view t) { return llm.for_task(t); }, args.track, stop);
        });
        if (!track) {
            print_error(track.error());
            return kExitProblem;
        }
        std::cout << "✔ Mood " << track->id << ": " << mood_names(config, track->moods) << "\n  " << track->mood_reason
                  << "\n";
        return kExitOk;
    }
    if (args.action == "report") {
        if (const int listed = print_music_list(paths, config, false); listed != kExitOk) {
            return listed;
        }
        CprHttpClient http;
        LlmRouter llm(config, http);
        auto list = with_interrupt([&](const std::stop_token& stop) {
            return suggest_songs(paths, config,
                                 args.no_ai ? LlmProviderFactory{} : LlmProviderFactory([&llm](std::string_view t) {
                                     return llm.for_task(t);
                                 }),
                                 stop);
        });
        if (!list) {
            print_error(list.error());
            return kExitProblem;
        }
        if (list->items.empty()) {
            std::cout << "\nStok lagu sudah cukup untuk semua mood.\n";
            return kExitOk;
        }
        std::cout << "\nSaran lagu yang perlu dicari"
                  << (list->made_by == models::TagOrigin::Ai ? " (dari AI)" : " (dari daftar mood)") << ":\n";
        for (const auto& item : list->items) {
            std::cout << std::format("- {}: {}–{} BPM; {}\n", mood_names(config, {item.mood}), item.bpm_min,
                                     item.bpm_max, item.note);
            std::string sources;
            for (const auto s : item.sources) {
                sources += (sources.empty() ? "" : ", ") + source_label(s);
            }
            std::string instruments;
            for (const auto& x : item.instruments) {
                instruments += (instruments.empty() ? "" : ", ") + x;
            }
            std::string keywords;
            for (const auto& x : item.keywords) {
                keywords += (keywords.empty() ? "" : ", ") + std::format("\"{}\"", x);
            }
            std::cout << "    instrumen: " << instruments << "\n    kata kunci: " << keywords
                      << "\n    cari di: " << sources << "\n";
        }
        std::cout << "Unduh lewat tombol unduh resmi situsnya, lalu taruh di " << (paths.music_dir() / "inbox").string()
                  << ".\n";
        return kExitOk;
    }
    std::cerr << "Kesalahan: aksi \"" << args.action << "\" tidak dikenal.\n";
    return kExitUsage;
}

int cmd_answer(const Paths& paths, const AnswerArgs& args) {
    if (auto project = load_project(paths, args.project); !project) {
        print_error(project.error());
        return kExitProblem;
    }
    if (args.task.empty()) {
        const auto tasks = list_manual_tasks(paths, args.project);
        if (tasks.empty()) {
            std::cout << "Tidak ada tugas Claude di proyek " << args.project
                      << ". Tugas muncul saat pipeline berhenti dengan status menunggu jawaban.\n";
            return kExitOk;
        }
        std::cout << "Tugas Claude di proyek " << args.project << ":\n";
        for (const auto& t : tasks) {
            const auto state = to_json(t).at("status").get<std::string>();
            std::cout << std::format("  {:<34} {}\n", t.task, state);
        }
        return kExitOk;
    }
    const int modes = static_cast<int>(args.show_prompt) + static_cast<int>(args.skip) + static_cast<int>(args.reopen) +
                      static_cast<int>(!args.file.empty());
    if (modes != 1) {
        std::cerr << "Kesalahan: pilih satu: file jawaban, --prompt, --lewati, atau --tanya-lagi.\n";
        return kExitUsage;
    }
    if (args.show_prompt) {
        auto text = manual_prompt(paths, args.project, args.task);
        if (!text) {
            print_error(text.error());
            return kExitProblem;
        }
        std::cout << *text;
        return kExitOk;
    }
    if (args.skip) {
        if (auto skipped = skip_manual_task(paths, args.project, args.task); !skipped) {
            print_error(skipped.error());
            return kExitProblem;
        }
        std::cout << "✔ Tugas " << args.task << " dikerjakan model lokal (llm.fallback). Lanjutkan: travelcut run "
                  << args.project << "\n";
        return kExitOk;
    }
    if (args.reopen) {
        if (auto reopened = reopen_manual_task(paths, args.project, args.task); !reopened) {
            print_error(reopened.error());
            return kExitProblem;
        }
        std::cout << "✔ Tugas " << args.task << " akan ditanyakan ke Claude lagi saat tahapnya dijalankan ulang.\n";
        return kExitOk;
    }
    std::string pasted;
    if (args.file == "-") {
        pasted.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
    } else {
        auto text = read_text_file(args.file);
        if (!text) {
            print_error(text.error());
            return kExitProblem;
        }
        pasted = std::move(*text);
    }
    auto answer = save_manual_answer(paths, args.project, args.task, pasted);
    if (!answer) {
        print_error(answer.error());
        return kExitProblem;
    }
    std::cout << "✔ Jawaban untuk " << args.task << " sesuai format dan tersimpan. Lanjutkan: travelcut run "
              << args.project << "\n";
    return kExitOk;
}

}  // namespace tc::cli

namespace tc::cli {

namespace {

int print_plan_check(const PlanCheck& check) {
    for (const auto& section : check.plan.sections) {
        std::cout << "  " << section.id << ":";
        for (const auto& seg : section.segments) {
            std::cout << " " << (seg.kind == models::SegmentKind::Narration ? "[" + seg.id + "]" : seg.id);
        }
        std::cout << "\n";
    }
    for (const auto& issue : check.issues) {
        std::cout << "  ! " << issue.message << "\n";
    }
    return check.issues.empty() ? kExitOk : kExitProblem;
}

template <class E>
std::optional<E> parse_choice(const std::string& text) {
    const nlohmann::json j = text;
    const E value = j.get<E>();
    if (nlohmann::json(value) != j) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

int cmd_narration(const Paths& paths, const Config& config, const NarrationArgs& args) {
    if (auto project = load_project(paths, args.project); !project) {
        print_error(project.error());
        return kExitUsage;
    }
    const auto filter = parse_choice<models::NoiseFilter>(args.filter);
    if (!filter) {
        std::cerr << "Kesalahan: filter \"" << args.filter << "\" tidak dikenal. Pilih afftdn, arnndn, atau tanpa.\n";
        return kExitUsage;
    }
    if (args.action == "import") {
        const auto slot = parse_choice<models::NarrationSlot>(args.slot);
        if (!slot) {
            std::cerr << "Kesalahan: tempat \"" << args.slot
                      << "\" tidak dikenal. Pilih intro, rekap_biaya, penutup, atau lainnya.\n";
            return kExitUsage;
        }
        auto bytes = read_text_file(args.file);
        if (!bytes) {
            print_error(bytes.error());
            return kExitUsage;
        }
        std::string ext = std::filesystem::path(args.file).extension().string();
        if (!ext.empty()) {
            ext.erase(0, 1);
        }
        ReprocProcessRunner process;
        std::cout << "Membersihkan noise dan menyamakan level suara...\n";
        auto take = add_narration(paths, config, process, args.project, {*slot, args.label, *filter, ext}, *bytes);
        if (!take) {
            print_error(take.error());
            return kExitProblem;
        }
        std::cout << std::format("✔ Narasi {} tersimpan: {:.1f} detik, {:.1f} LUFS (suara klip {:.1f} LUFS).\n",
                                 take->id, take->duration_s, take->loudness_lufs, take->target_lufs);
        std::cout << "Berikutnya: travelcut narration place " << args.project << " " << take->id << "\n";
        return kExitOk;
    }
    if (args.action == "list") {
        auto list = load_narration(paths, args.project);
        if (!list) {
            print_error(list.error());
            return kExitProblem;
        }
        if (list->takes.empty()) {
            std::cout << "Belum ada rekaman narasi. Rekam di halaman Narasi & Warna, atau: travelcut narration import "
                      << args.project << " rekaman.m4a --tempat intro\n";
            return kExitOk;
        }
        std::optional<models::EditPlan> plan;
        if (auto inputs = load_plan_inputs(paths, args.project, args.format)) {
            if (auto loaded = load_document<models::EditPlan>(inputs->plan_file(paths))) {
                plan = std::move(*loaded);
            }
        }
        for (const auto& t : list->takes) {
            std::string where = "belum ditempatkan";
            if (plan) {
                if (const auto place = narration_place(*plan, t.id)) {
                    where = std::format("{} posisi {}", place->section_id, place->position + 1);
                }
            }
            std::cout << std::format("  {:<16} {:<12} {:>5.1f} dtk  {:<7} {}{}\n", t.id, narration_slot_label(t.slot),
                                     t.duration_s, nlohmann::json(t.noise_filter).get<std::string>(), where,
                                     t.label.empty() ? "" : "  (" + t.label + ")");
        }
        return kExitOk;
    }
    if (args.action == "place") {
        NarrationPlacement placement{args.format, args.section, std::nullopt, args.clip, args.start_s};
        if (args.position) {
            if (*args.position == 0) {
                std::cerr << "Kesalahan: --posisi mulai dari 1.\n";
                return kExitUsage;
            }
            placement.position = *args.position - 1;
        }
        auto check = place_narration_take(paths, args.project, args.take, placement);
        if (!check) {
            print_error(check.error());
            return kExitProblem;
        }
        std::cout << "✔ Narasi " << args.take << " ditempatkan; rencana edit sekarang:\n";
        return print_plan_check(*check);
    }
    if (args.action == "unplace") {
        auto check = unplace_narration_take(paths, args.project, args.take, args.format);
        if (!check) {
            print_error(check.error());
            return kExitProblem;
        }
        std::cout << "✔ Narasi " << args.take << " dikeluarkan dari rencana edit (rekamannya tetap ada).\n";
        return print_plan_check(*check);
    }
    if (args.action == "filter") {
        ReprocProcessRunner process;
        auto take = reprocess_narration(paths, config, process, args.project, args.take, *filter);
        if (!take) {
            print_error(take.error());
            return kExitProblem;
        }
        std::cout << std::format("✔ Narasi {} diproses ulang dengan filter {}: {:.1f} detik.\n", take->id, args.filter,
                                 take->duration_s);
        return kExitOk;
    }
    if (args.action == "delete") {
        if (auto deleted = delete_narration(paths, args.project, args.take); !deleted) {
            print_error(deleted.error());
            return kExitProblem;
        }
        std::cout << "✔ Narasi " << args.take << " dihapus, juga dari rencana edit.\n";
        return kExitOk;
    }
    return kExitUsage;
}

int cmd_color(const Paths& paths, const ColorArgs& args) {
    if (auto project = load_project(paths, args.project); !project) {
        print_error(project.error());
        return kExitUsage;
    }
    if (args.on && args.off) {
        std::cerr << "Kesalahan: pilih --nyala atau --mati, jangan keduanya.\n";
        return kExitUsage;
    }
    auto match = ensure_color_match(paths, args.project, args.remeasure);
    if (match && (args.on || args.off || args.reference)) {
        match = update_color_match(paths, args.project,
                                   args.on || args.off ? std::optional<bool>(args.on) : std::nullopt, args.reference);
    }
    if (!match) {
        print_error(match.error());
        return kExitProblem;
    }
    if (args.json) {
        std::cout << nlohmann::json(*match).dump(2) << "\n";
        return kExitOk;
    }
    if (match->devices.empty()) {
        std::cout << "Belum ada keyframe untuk diukur. Jalankan dulu: travelcut run " << args.project
                  << " --to analyze\n";
        return kExitOk;
    }
    std::cout << "Penyamaan warna: " << (match->enabled ? "nyala" : "mati") << "; acuan: " << match->reference_device
              << (match->reference_chosen ? " (pilihan Anda)" : " (footage terbanyak)") << "\n";
    for (const auto& d : match->devices) {
        std::string state = "dikoreksi";
        if (d.device == match->reference_device) {
            state = "acuan";
        } else if (color_fix_filter(d).empty()) {
            state = "sudah mirip";
        }
        std::cout << std::format("  {:<20} {:>3} klip {:>6.0f} dtk  rata-rata RGB {:.0f}/{:.0f}/{:.0f}  {}\n", d.device,
                                 d.clips, d.footage_s, d.mean[0], d.mean[1], d.mean[2], state);
    }
    if (!color_match_active(*match)) {
        std::cout << (match->devices.size() < 2 ? "Hanya satu perangkat: tidak ada yang perlu disamakan.\n"
                                                : "Koreksi tidak dipakai saat render.\n");
    }
    return kExitOk;
}

int cmd_brand(const Paths& paths, const BrandArgs& args) {
    const auto dir = paths.brand_dir();
    if (args.action == "font") {
        const std::filesystem::path font(args.font_file);
        const auto name = font.filename().string();
        if (!valid_font_file_name(name)) {
            std::cerr << "Kesalahan: " << name << " bukan file font .ttf atau .otf.\n";
            return kExitUsage;
        }
        auto license = read_text_file(args.license_file);
        if (!license) {
            std::cerr << "Kesalahan: font ditolak tanpa file lisensi. Sertakan --lisensi OFL.txt dari unduhan "
                         "font itu.\n";
            return kExitUsage;
        }
        const auto kind = recognize_font_license(*license);
        if (kind.empty()) {
            std::cerr << "Kesalahan: " << args.license_file
                      << " tidak dikenali sebagai lisensi bebas (misalnya SIL Open Font License). Font ditolak; "
                         "pilih font OFL, misalnya dari fonts.google.com.\n";
            return kExitProblem;
        }
        auto bytes = read_text_file(font);
        if (!bytes) {
            print_error(bytes.error());
            return kExitUsage;
        }
        std::error_code ec;
        std::filesystem::create_directories(dir / "fonts", ec);
        if (auto saved = write_text_file_atomic(dir / "fonts" / (font.stem().string() + ".license.txt"), *license);
            !saved) {
            print_error(saved.error());
            return kExitProblem;
        }
        if (auto saved = write_text_file_atomic(dir / "fonts" / name, *bytes); !saved) {
            print_error(saved.error());
            return kExitProblem;
        }
        std::cout << "✔ Font " << name << " (" << kind << ") tersimpan di brand/fonts.\n"
                  << "Pakai sebagai font judul di Pengaturan, atau di style.yaml: fonts.title: \"" << name << "\"\n";
        return kExitOk;
    }
    const auto brand = scan_brand(dir);
    if (args.json) {
        nlohmann::json fonts = nlohmann::json::array();
        for (const auto& f : brand.fonts) {
            fonts.push_back({{"name", f.name}, {"license", f.license}, {"usable", f.usable()}, {"problem", f.problem}});
        }
        const auto file = [](const std::optional<std::filesystem::path>& p) -> nlohmann::json {
            return p ? nlohmann::json(p->filename().string()) : nlohmann::json(nullptr);
        };
        std::cout << nlohmann::json{{"folder", dir.string()},
                                    {"logo", file(brand.logo)},
                                    {"intro", file(brand.intro)},
                                    {"outro", file(brand.outro)},
                                    {"end_screen", file(brand.end_screen)},
                                    {"fonts", fonts}}
                         .dump(2)
                  << "\n";
        return kExitOk;
    }
    std::cout << "Folder brand: " << dir.string() << "\n";
    const auto line = [](const char* label, const std::optional<std::filesystem::path>& p, const char* hint) {
        std::cout << std::format("  {:<12} {}\n", label, p ? "✔ " + p->filename().string() : std::string("– ") + hint);
    };
    line("Logo", brand.logo, "belum ada (logo.png, latar transparan)");
    line("Intro", brand.intro, "belum ada (intro.mov/.webm/.mp4, maks 3 detik)");
    line("Outro", brand.outro, "belum ada (outro.mp4 untuk latar end screen)");
    line("End screen", brand.end_screen, "belum ada (end_screen.png)");
    if (brand.fonts.empty()) {
        std::cout << "  Font         – belum ada; tambahkan: travelcut brand font Nunito-Black.ttf --lisensi OFL.txt\n";
    }
    bool problem = false;
    for (const auto& f : brand.fonts) {
        std::cout << std::format("  Font         {} {}{}\n", f.usable() ? "✔" : "✖", f.name,
                                 f.usable() ? " (" + f.license + ")" : ": " + f.problem);
        problem = problem || !f.usable();
    }
    return problem ? kExitProblem : kExitOk;
}

}  // namespace tc::cli
