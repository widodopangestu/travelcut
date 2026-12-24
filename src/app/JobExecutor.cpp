#include "app/JobExecutor.hpp"

#include <algorithm>
#include <format>

#include "app/Pipeline.hpp"
#include "app/ShotJobs.hpp"
#include "core/Backup.hpp"
#include "core/Document.hpp"
#include "core/Logging.hpp"
#include "core/ProjectStore.hpp"
#include "core/TimeUtil.hpp"
#include "services/ProcessRunner.hpp"
#include "stages/QualityStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kPercent = 100.0;

double percent_of(std::uint64_t done, std::uint64_t total) {
    return total == 0 ? kPercent : kPercent * static_cast<double>(done) / static_cast<double>(total);
}

Result<void> run_check(const Paths& paths, const Config& config, const models::Job& job,
                       const ProgressCallback& progress, const std::stop_token& stop) {
    auto lock = wait_project_lock(paths, job.project, progress, stop);
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    auto log = project_logger(paths, job.project);
    ReprocProcessRunner process;
    StageContext ctx{paths, config, job.project, *log, progress, stop};
    QualityStage stage(process, QualityOptions{job.preview, job.format.value_or("")});
    return stage.run(ctx);
}

}  // namespace

bool is_job_stage(std::string_view stage) {
    const auto names = pipeline_stage_names();
    return stage == kAllStages || stage == kBackupJob || stage == kShotListJob || stage == kGapJob ||
           std::ranges::find(names, stage) != names.end();
}

Result<std::string> run_backup(const Paths& paths, const std::string& project_id, const std::string& target,
                               bool verify, const ProgressCallback& progress, const std::stop_token& stop) {
    auto project = load_project(paths, project_id);
    if (!project) {
        return tl::unexpected(project.error());
    }
    const auto status_file = paths.project_file(project_id, models::DocumentTraits<models::BackupStatus>::file_name);
    models::BackupStatus status;
    if (auto loaded = load_document<models::BackupStatus>(status_file)) {
        status = std::move(*loaded);
    } else if (loaded.error().code != ErrorCode::NotFound) {
        return tl::unexpected(loaded.error());
    }
    auto sources = backup_sources(*project);
    if (!sources) {
        return tl::unexpected(sources.error());
    }
    std::string summary;
    if (!target.empty()) {
        const auto copy_progress = [&](const BackupProgress& p) {
            if (progress) {
                progress({"backup", percent_of(p.done_bytes, p.total_bytes), "Menyalin " + p.current});
            }
        };
        auto result = copy_with_checksum(*sources, fs::path(target) / project_id, copy_progress, stop);
        if (!result) {
            return tl::unexpected(result.error());
        }
        summary = std::format("{} file disalin, {} sudah ada dan sama; semua checksum SHA-256 cocok.", result->copied,
                              result->already_ok);
        record_copy(status, std::move(result->copy));
        if (auto saved = save_document(status_file, status); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    if (verify) {
        std::vector<std::string> problems;
        for (auto& copy : status.copies) {
            const auto verify_progress = [&](const BackupProgress& p) {
                if (progress) {
                    progress({"backup", percent_of(p.done_bytes, p.total_bytes), "Memeriksa " + p.current});
                }
            };
            auto checked = verify_copy(copy, verify_progress, stop);
            if (!checked) {
                if (checked.error().code == ErrorCode::Cancelled) {
                    return tl::unexpected(checked.error());
                }
                problems.push_back(copy.target_dir + ": " + checked.error().message);
                continue;
            }
            if (checked->ok()) {
                copy.verified_at = now_iso8601_utc();
            } else {
                problems.push_back(std::format("{}: {} file hilang, {} file isinya berubah", copy.target_dir,
                                               checked->missing.size(), checked->different.size()));
            }
        }
        if (auto saved = save_document(status_file, status); !saved) {
            return tl::unexpected(saved.error());
        }
        if (!problems.empty()) {
            std::string detail;
            for (const auto& p : problems) {
                detail += p + "\n";
            }
            return make_error(ErrorCode::Validation,
                              "Ada salinan yang rusak atau tidak lengkap. Jalankan backup lagi ke folder itu, atau "
                              "buat salinan di disk lain.",
                              detail);
        }
        summary += (summary.empty() ? "" : " ") + std::format("{} salinan diperiksa dan cocok.", status.copies.size());
    }
    return summary;
}

JobExecutor make_job_executor(const Paths& paths, std::function<Result<Config>()> load_config) {
    return [&paths, load_config = std::move(load_config)](const models::Job& job, const ProgressCallback& progress,
                                                          const std::stop_token& stop) -> Result<void> {
        auto config = load_config();
        if (!config) {
            return tl::unexpected(config.error());
        }
        if (job.stage == kBackupJob) {
            if (!job.target && !job.verify) {
                return make_error(ErrorCode::InvalidArgument, "Pilih folder tujuan backup atau minta pemeriksaan.");
            }
            auto done = run_backup(paths, job.project, job.target.value_or(""), job.verify, progress, stop);
            if (!done) {
                return tl::unexpected(done.error());
            }
            return {};
        }
        if (job.stage == "check") {
            return run_check(paths, *config, job, progress, stop);
        }
        if (job.stage == kShotListJob || job.stage == kGapJob) {
            auto log = project_logger(paths, job.project);
            return run_shot_job(paths, *config, {job.project, job.stage, !job.no_ai, true}, *log, progress, stop);
        }
        PipelineRequest request;
        request.project = job.project;
        request.render.preview = job.preview;
        request.render.format = job.format.value_or("");
        request.wait_for_lock = true;
        if (job.stage != kAllStages) {
            request.run.to = job.stage;
            if (job.rerun) {
                request.run.from = job.stage;
            }
        } else if (job.rerun) {
            request.run.from = pipeline_stage_names().front();
        }
        auto log = project_logger(paths, job.project);
        auto summary = run_pipeline(paths, *config, request, *log, progress, stop);
        if (!summary) {
            return tl::unexpected(summary.error());
        }
        return {};
    };
}

}  // namespace tc
