#pragma once

#include <functional>
#include <string>
#include <vector>

#include "app/JobManager.hpp"
#include "core/Config.hpp"
#include "core/Paths.hpp"

namespace tc {

// Stages a job may name, besides the pipeline stages: "semua" (whole pipeline) and "backup".
inline constexpr std::string_view kAllStages = "semua";
inline constexpr std::string_view kBackupJob = "backup";

// True for every value accepted as Job::stage.
bool is_job_stage(std::string_view stage);

// Turns a job into work:
// - a pipeline stage X runs the pipeline up to and including X (like `travelcut run --to X`),
//   from X when `rerun` is set; "semua" runs the whole pipeline;
// - "check" only checks the existing render (like `travelcut check`);
// - "shotlist" makes the shot list, "evaluasi" evaluates footage against it (`no_ai`: rules only);
// - "backup" copies the footage to `target` and/or verifies the recorded copies.
// The configuration is read again for every job so settings changes apply at once.
JobExecutor make_job_executor(const Paths& paths, std::function<Result<Config>()> load_config);

// Backup with progress, shared with the CLI's behaviour (copy, then optionally verify).
Result<std::string> run_backup(const Paths& paths, const std::string& project, const std::string& target, bool verify,
                               const ProgressCallback& progress, const std::stop_token& stop);

}  // namespace tc
