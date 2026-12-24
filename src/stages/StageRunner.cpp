#include "stages/StageRunner.hpp"

#include <chrono>
#include <system_error>

#include "core/Document.hpp"
#include "core/TimeUtil.hpp"

namespace tc {

StageRunner::StageRunner(std::vector<std::unique_ptr<IStage>> stages) : stages_(std::move(stages)) {}

std::vector<std::string> StageRunner::stage_names() const {
    std::vector<std::string> names;
    names.reserve(stages_.size());
    for (const auto& stage : stages_) {
        names.emplace_back(stage->name());
    }
    return names;
}

Result<std::size_t> StageRunner::index_of(const std::string& name) const {
    for (std::size_t i = 0; i < stages_.size(); ++i) {
        if (stages_[i]->name() == name) {
            return i;
        }
    }
    std::string choices;
    for (const auto& stage_name : stage_names()) {
        choices += (choices.empty() ? "" : ", ") + stage_name;
    }
    return make_error(ErrorCode::InvalidArgument,
                      "Tahap \"" + name + "\" tidak dikenal. Pilihan yang tersedia: " + choices + ".");
}

void StageRunner::record(const StageContext& ctx, const std::string& stage, const std::string& started_at,
                         double seconds, const Error* error) {
    const auto path = ctx.paths.project_file(ctx.project, models::DocumentTraits<models::WorkLog>::file_name);
    models::WorkLog log;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        auto loaded = load_document<models::WorkLog>(path);
        if (!loaded) {
            ctx.log.warn("worklog.json tidak bisa dibaca, durasi tahap {} tidak dicatat: {}", stage,
                         loaded.error().message);
            return;
        }
        log = std::move(*loaded);
    }
    models::RunStatus status = models::RunStatus::Ok;
    if (error != nullptr) {
        status = error->code == ErrorCode::Cancelled ? models::RunStatus::Cancelled : models::RunStatus::Failed;
    }
    log.stage_runs.push_back(models::StageRun{stage, started_at, seconds, status});
    if (auto saved = save_document(path, log); !saved) {
        ctx.log.warn("Durasi tahap {} tidak bisa dicatat: {}", stage, saved.error().message);
    }
}

Result<RunSummary> StageRunner::run(StageContext& ctx, const RunOptions& options) {
    std::size_t first = 0;
    std::size_t last = stages_.empty() ? 0 : stages_.size() - 1;
    if (options.from) {
        auto index = index_of(*options.from);
        if (!index) {
            return tl::unexpected(index.error());
        }
        first = *index;
    }
    if (options.to) {
        auto index = index_of(*options.to);
        if (!index) {
            return tl::unexpected(index.error());
        }
        last = *index;
    }
    if (first > last) {
        return make_error(ErrorCode::InvalidArgument, "Tahap --from (" + options.from.value_or("") +
                                                          ") harus sebelum atau sama dengan tahap --to (" +
                                                          options.to.value_or("") + ").");
    }

    RunSummary summary;
    for (std::size_t i = 0; i < stages_.size() && i <= last; ++i) {
        IStage& stage = *stages_[i];
        const std::string name(stage.name());
        const bool forced = options.from.has_value() && i >= first;
        if (i < first) {
            ctx.log.info("Tahap {} dilewati (mulai dari tahap {}).", name, options.from.value_or(""));
            summary.skipped.push_back(name);
            continue;
        }
        if (!forced && stage.is_complete(ctx)) {
            ctx.log.info("Tahap {} dilewati karena sudah selesai.", name);
            summary.skipped.push_back(name);
            continue;
        }
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Proses dibatalkan sebelum tahap " + name + ".");
        }
        ctx.log.info("Tahap {} dimulai.", name);
        ctx.report(name, 0.0, "Mulai");
        const std::string started_at = now_iso8601_utc();
        const auto begin = std::chrono::steady_clock::now();
        ctx.fresh = options.from.has_value() && i == first;
        auto result = stage.run(ctx);
        ctx.fresh = false;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        record(ctx, name, started_at, seconds, result ? nullptr : &result.error());
        if (!result) {
            ctx.log.error("Tahap {} gagal: {} {}", name, result.error().message, result.error().detail);
            return tl::unexpected(result.error());
        }
        constexpr double kDone = 100.0;
        ctx.report(name, kDone, "Selesai");
        ctx.log.info("Tahap {} selesai dalam {:.1f} detik.", name, seconds);
        summary.ran.push_back(name);
    }
    return summary;
}

}  // namespace tc
