#include "core/WorkTime.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <stop_token>

#include "core/Document.hpp"
#include "core/FileLock.hpp"

namespace tc {

namespace {

constexpr std::string_view kWorkLogLock = "worklog.lock";
constexpr double kSecondsPerMinute = 60.0;
constexpr double kMinutesPerHour = 60.0;

std::filesystem::path log_file(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<models::WorkLog>::file_name);
}

// Loads, changes and saves worklog.json under the lock.
template <class Change>
Result<models::WorkLog> change_log(const Paths& paths, const std::string& project, const Change& change) {
    auto lock = FileLock::lock(paths.project_file(project, kWorkLogLock), std::stop_token{}, [] {});
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    auto log = load_work_log(paths, project);
    if (!log) {
        return tl::unexpected(log.error());
    }
    if (auto changed = change(*log); !changed) {
        return tl::unexpected(changed.error());
    }
    if (auto saved = save_document(log_file(paths, project), *log); !saved) {
        return tl::unexpected(saved.error());
    }
    return log;
}

bool valid_date(std::string_view date) {
    constexpr std::size_t kLength = 10;
    if (date.size() != kLength || date[4] != '-' || date[7] != '-') {  // NOLINT(readability-magic-numbers)
        return false;
    }
    return std::ranges::all_of(date, [](char c) { return c == '-' || (c >= '0' && c <= '9'); });
}

double round1(double v) {
    constexpr double kTenth = 10.0;
    return std::round(v * kTenth) / kTenth;
}

}  // namespace

const std::vector<WorkStep>& work_steps() {
    static const std::vector<WorkStep> steps = {{"rencana_rekam", "Rencana rekam (brief, shot list)"},
                                                {"di_lokasi", "Merekam di lokasi"},
                                                {"malam", "Malam hari: salin, backup, proses"},
                                                {"klip_scene", "Cek klip & scene"},
                                                {"rencana_edit", "Rencana edit"},
                                                {"narasi_musik", "Narasi, musik & biaya"},
                                                {"preview", "Menonton preview & memperbaiki"},
                                                {"final", "Render final & pemeriksa kualitas"},
                                                {"publikasi", "Publikasi (thumbnail, judul, upload)"},
                                                {"sesudah_tayang", "Sesudah tayang (komentar, analitik)"},
                                                {"lainnya", "Lainnya"}};
    return steps;
}

Result<void> check_work_step(std::string_view step) {
    const auto& steps = work_steps();
    if (std::ranges::any_of(steps, [&](const WorkStep& s) { return s.id == step; })) {
        return {};
    }
    std::string names;
    for (const auto& s : steps) {
        names += (names.empty() ? "" : ", ") + s.id;
    }
    return make_error(ErrorCode::InvalidArgument,
                      std::format("Langkah \"{}\" tidak dikenal. Pilihan: {}.", step, names));
}

Result<models::WorkLog> load_work_log(const Paths& paths, const std::string& project) {
    auto loaded = load_document<models::WorkLog>(log_file(paths, project));
    if (!loaded && loaded.error().code == ErrorCode::NotFound) {
        return models::WorkLog{};
    }
    return loaded;
}

Result<models::WorkLog> add_manual_work(const Paths& paths, const std::string& project,
                                        const models::ManualWork& entry) {
    if (auto step = check_work_step(entry.step); !step) {
        return tl::unexpected(step.error());
    }
    if (!(entry.minutes > 0.0) || entry.minutes > kMaxMinutesPerEntry) {
        return make_error(ErrorCode::InvalidArgument, "Menit harus lebih dari 0 dan paling banyak 1440 (24 jam).");
    }
    if (!valid_date(entry.date)) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal harus berbentuk YYYY-MM-DD, misalnya 2026-07-20.");
    }
    return change_log(paths, project, [&](models::WorkLog& log) -> Result<void> {
        auto added = entry;
        added.source = models::WorkSource::Manual;
        log.manual.push_back(std::move(added));
        return {};
    });
}

Result<models::WorkLog> add_active_time(const Paths& paths, const std::string& project, const std::string& step,
                                        double seconds, const std::string& date) {
    if (auto valid = check_work_step(step); !valid) {
        return tl::unexpected(valid.error());
    }
    if (!(seconds > 0.0) || seconds > kMaxActiveSecondsPerReport) {
        return make_error(
            ErrorCode::InvalidArgument,
            std::format("Waktu aktif per laporan harus antara 0 dan {:.0f} detik.", kMaxActiveSecondsPerReport));
    }
    if (!valid_date(date)) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal harus berbentuk YYYY-MM-DD, misalnya 2026-07-20.");
    }
    return change_log(paths, project, [&](models::WorkLog& log) -> Result<void> {
        const auto it = std::ranges::find_if(log.manual, [&](const models::ManualWork& m) {
            return m.source == models::WorkSource::Auto && m.step == step && m.date == date;
        });
        const double minutes = seconds / kSecondsPerMinute;
        // A first report shorter than 3 seconds would round to 0, which the schema refuses.
        constexpr double kMinMinutes = 0.1;
        if (it == log.manual.end()) {
            log.manual.push_back({step, std::max(kMinMinutes, round1(minutes)), date, "", models::WorkSource::Auto});
        } else {
            it->minutes = std::min(kMaxMinutesPerEntry, std::max(kMinMinutes, round1(it->minutes + minutes)));
        }
        return {};
    });
}

Result<void> add_stage_run(const Paths& paths, const std::string& project, const models::StageRun& run) {
    auto changed = change_log(paths, project, [&](models::WorkLog& log) -> Result<void> {
        log.stage_runs.push_back(run);
        return {};
    });
    if (!changed) {
        return tl::unexpected(changed.error());
    }
    return {};
}

WorkSummary summarize_work(const models::Project& project, const models::WorkLog& log) {
    WorkSummary s;
    s.project = project.id;
    s.name = project.name;
    s.status = project.status;
    s.upload_date = project.upload_date;
    for (const auto& m : log.manual) {
        s.manual_min += m.minutes;
        s.steps[m.step] += m.minutes;
        if (m.source == models::WorkSource::Auto) {
            s.auto_min += m.minutes;
        }
    }
    for (const auto& r : log.stage_runs) {
        s.machine_min += r.duration_s / kSecondsPerMinute;
    }
    s.manual_min = round1(s.manual_min);
    s.auto_min = round1(s.auto_min);
    s.machine_min = round1(s.machine_min);
    for (auto& [step, minutes] : s.steps) {
        minutes = round1(minutes);
    }
    return s;
}

WorkOverview work_overview(std::vector<WorkSummary> videos, double target_hours) {
    WorkOverview out;
    out.target_hours = target_hours;
    double total = 0.0;
    std::map<std::string, double> steps;
    for (const auto& v : videos) {
        if (v.status != models::ProjectStatus::Published || v.manual_min <= 0.0) {
            continue;
        }
        ++out.counted;
        total += v.manual_min;
        for (const auto& [step, minutes] : v.steps) {
            steps[step] += minutes;
        }
    }
    if (out.counted > 0) {
        out.avg_hours = round1(total / kMinutesPerHour / out.counted);
        for (const auto& [step, minutes] : steps) {
            out.avg_step_min[step] = round1(minutes / out.counted);
        }
    }
    out.videos = std::move(videos);
    return out;
}

}  // namespace tc
