#include "app/Pipeline.hpp"

#include <memory>

#include <spdlog/sinks/null_sink.h>

#include "core/ProjectStore.hpp"
#include "core/QualityStandard.hpp"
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
#include "stages/TranscribeStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

// Everything the stages call out to; lives as long as one pipeline run.
struct Services {
    explicit Services(const Paths& paths, const Config& config)
        : llm(config, http), gpu(&llm.model_releaser(), paths.gpu_lock_file()) {}

    ReprocProcessRunner process;
    SystemProbe system;
    CprHttpClient http;
    LlmProviders llm;
    GpuScheduler gpu;
};

std::vector<std::unique_ptr<IStage>> make_stages(Services& s, const Paths& paths, const Config& config,
                                                 const RenderOptions& render, const QualityThresholds& footage) {
    auto for_task = [&llm = s.llm](std::string_view task) { return llm.for_task(task); };
    std::vector<std::unique_ptr<IStage>> stages;
    stages.push_back(std::make_unique<IngestStage>(s.process, s.system));
    const fs::path model = paths.models_dir() / config.whisper.model;
    stages.push_back(
        std::make_unique<TranscribeStage>(s.process, [model] { return make_whisper_engine(model); }, &s.gpu));
    stages.push_back(std::make_unique<AnalyzeStage>(s.process, for_task, footage));
    stages.push_back(std::make_unique<PlanStage>(for_task));
    stages.push_back(std::make_unique<MusicStage>(s.process, render.format));
    stages.push_back(std::make_unique<RenderStage>(s.process, s.system, &s.gpu, render));
    stages.push_back(std::make_unique<ThumbnailStage>(s.process, for_task, render.format));
    stages.push_back(std::make_unique<MetadataStage>(for_task, render.format));
    stages.push_back(std::make_unique<QualityStage>(s.process, QualityOptions{render.preview, render.format}));
    return stages;
}

Result<QualityThresholds> footage_thresholds(const Paths& paths, const models::Project& project,
                                             const RenderOptions& render) {
    auto standard = load_quality_standard(paths.quality_file(), render.format.empty() ? project.format : render.format);
    if (!standard) {
        return tl::unexpected(standard.error());
    }
    return standard->footage;
}

}  // namespace

std::vector<std::string> pipeline_stage_names() {
    return {"ingest", "transcribe", "analyze", "plan", "music", "render", "thumbnail", "metadata", "check"};
}

Result<FileLock> lock_project(const Paths& paths, const std::string& project) {
    auto lock = FileLock::try_lock(paths.project_dir(project) / ".lock");
    if (!lock && lock.error().code == ErrorCode::Conflict) {
        return make_error(ErrorCode::Conflict,
                          "Proyek " + project +
                              " sedang diproses oleh program TravelCut lain (CLI atau server). Tunggu sampai "
                              "selesai, atau batalkan proses itu dulu.");
    }
    return lock;
}

Result<FileLock> wait_project_lock(const Paths& paths, const std::string& project, const ProgressCallback& progress,
                                   const std::stop_token& stop) {
    return FileLock::lock(paths.project_dir(project) / ".lock", stop, [&] {
        if (progress) {
            progress({"", 0.0, "Menunggu program TravelCut lain selesai memproses proyek ini…"});
        }
    });
}

Result<RunSummary> run_pipeline(const Paths& paths, const Config& config, const PipelineRequest& request,
                                spdlog::logger& log, const ProgressCallback& progress, const std::stop_token& stop) {
    auto project = load_project(paths, request.project);
    if (!project) {
        return tl::unexpected(project.error());
    }
    auto footage = footage_thresholds(paths, *project, request.render);
    if (!footage) {
        return tl::unexpected(footage.error());
    }
    auto lock = request.wait_for_lock ? wait_project_lock(paths, request.project, progress, stop)
                                      : lock_project(paths, request.project);
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    Services services(paths, config);
    StageRunner runner(make_stages(services, paths, config, request.render, *footage));
    StageContext ctx{paths, config, request.project, log, progress, stop};
    return runner.run(ctx, request.run);
}

std::vector<StageState> stage_states(const Paths& paths, const Config& config, const std::string& project,
                                     const RenderOptions& render) {
    std::vector<StageState> states;
    auto loaded = load_project(paths, project);
    if (!loaded) {
        return states;
    }
    const auto footage = footage_thresholds(paths, *loaded, render).value_or(QualityThresholds{});
    Services services(paths, config);
    const auto stages = make_stages(services, paths, config, render, footage);
    spdlog::logger quiet("status", std::make_shared<spdlog::sinks::null_sink_mt>());
    const StageContext ctx{paths, config, project, quiet, {}, {}};
    for (const auto& stage : stages) {
        states.push_back({std::string(stage->name()), stage->is_complete(ctx)});
    }
    return states;
}

}  // namespace tc
