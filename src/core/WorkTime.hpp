#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// The 10 steps of "Alur kerja pengguna" plus "lainnya"; ids are stored in worklog.json.
struct WorkStep {
    std::string id;
    std::string label;
};
TC_DEFINE_JSON(WorkStep, id, label)

const std::vector<WorkStep>& work_steps();
Result<void> check_work_step(std::string_view step);

inline constexpr double kMaxMinutesPerEntry = 1440.0;
// One heartbeat of the web app may report at most this much active time.
inline constexpr double kMaxActiveSecondsPerReport = 300.0;

// worklog.json of a project; an empty log when the file does not exist yet. The caller checks
// that the project exists.
Result<models::WorkLog> load_work_log(const Paths& paths, const std::string& project);

// All writers (stage runs, manual entries, active time from the web app) go through these, under
// a short lock work/<project>/worklog.lock, so no entry is lost when they write at once.
Result<models::WorkLog> add_manual_work(const Paths& paths, const std::string& project,
                                        const models::ManualWork& entry);
// Adds measured active time to today's automatic entry of that step (one entry per step and day).
Result<models::WorkLog> add_active_time(const Paths& paths, const std::string& project, const std::string& step,
                                        double seconds, const std::string& date);
Result<void> add_stage_run(const Paths& paths, const std::string& project, const models::StageRun& run);

// Minutes per step and totals of one project.
struct WorkSummary {
    std::string project;
    std::string name;
    models::ProjectStatus status{models::ProjectStatus::Planned};
    std::optional<std::string> upload_date;
    double manual_min{0.0};               // manual + automatic
    double auto_min{0.0};                 // the automatic part
    double machine_min{0.0};              // stage runs
    std::map<std::string, double> steps;  // step -> minutes
};
TC_DEFINE_JSON(WorkSummary, project, name, status, upload_date, manual_min, auto_min, machine_min, steps)

WorkSummary summarize_work(const models::Project& project, const models::WorkLog& log);

// Average hours of work per video, counted over published videos that have recorded time
// (videos still in progress would pull the average down).
struct WorkOverview {
    std::vector<WorkSummary> videos;  // newest first
    int counted{0};
    std::optional<double> avg_hours;
    std::map<std::string, double> avg_step_min;
    double target_hours{4.0};
};
TC_DEFINE_JSON(WorkOverview, videos, counted, avg_hours, avg_step_min, target_hours)

WorkOverview work_overview(std::vector<WorkSummary> videos, double target_hours);

}  // namespace tc
