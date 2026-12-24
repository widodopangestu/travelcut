#include "app/ShotJobs.hpp"

#include "app/Pipeline.hpp"
#include "services/HttpClient.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/ShotStages.hpp"

namespace tc {

Result<void> run_shot_job(const Paths& paths, const Config& config, const ShotJobRequest& request, spdlog::logger& log,
                          const ProgressCallback& progress, const std::stop_token& stop) {
    auto lock = request.wait_for_lock ? wait_project_lock(paths, request.project, progress, stop)
                                      : lock_project(paths, request.project);
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    CprHttpClient http;
    LlmRouter llm(config, http, ManualContext{&paths, request.project});
    const LlmProviderFactory for_task = [&llm](std::string_view task) { return llm.for_task(task); };
    StageContext ctx{paths, config, request.project, log, progress, stop};
    if (request.kind == kGapJob) {
        GapStage stage(for_task, request.use_ai);
        return stage.run(ctx);
    }
    ShotPlanStage stage(for_task, request.use_ai);
    return stage.run(ctx);
}

}  // namespace tc
