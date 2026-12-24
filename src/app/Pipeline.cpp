#include "app/Pipeline.hpp"

#include <memory>
#include <set>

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
#include "stages/OutputStages.hpp"
#include "stages/PlanStage.hpp"
#include "stages/PublishStages.hpp"
#include "stages/QualityStage.hpp"
#include "stages/ShortsPlanStage.hpp"
#include "stages/TranscribeStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

// Everything the stages call out to; lives as long as one pipeline run.
struct Services {
    Services(const Paths& paths, const Config& config, const std::string& project)
        : llm(config, http, ManualContext{&paths, project}), gpu(&llm.model_releaser(), paths.gpu_lock_file()) {}

    ReprocProcessRunner process;
    SystemProbe system;
    CprHttpClient http;
    LlmRouter llm;
    GpuScheduler gpu;
};

using Units = std::vector<PerOutputStage::Unit>;

// The outputs the request is about (all of the project's by default).
Result<std::vector<VideoOutput>> outputs_of(const StageContext& ctx, const RenderOptions& render) {
    return select_outputs(ctx.paths, ctx.project, render.format);
}

std::vector<std::unique_ptr<IStage>> make_stages(Services& s, const Paths& paths, const Config& config,
                                                 const RenderOptions& render, const QualityThresholds& footage) {
    auto for_task = [&llm = s.llm](std::string_view task) { return llm.for_task(task); };
    std::vector<std::unique_ptr<IStage>> stages;
    stages.push_back(std::make_unique<IngestStage>(s.process, s.system));
    const fs::path model = paths.models_dir() / config.whisper.model;
    stages.push_back(
        std::make_unique<TranscribeStage>(s.process, [model] { return make_whisper_engine(model); }, &s.gpu));
    stages.push_back(std::make_unique<AnalyzeStage>(s.process, for_task, footage));

    // plan: story outputs one by one; all Shorts of a format at once (different moments each).
    stages.push_back(
        std::make_unique<PerOutputStage>("plan", [for_task, render](const StageContext& ctx) -> Result<Units> {
            auto outputs = outputs_of(ctx, render);
            if (!outputs) {
                return tl::unexpected(outputs.error());
            }
            Units units;
            std::set<std::string> shorts_planned;  // one Shorts stage plans every Short of its format
            for (const auto& o : *outputs) {
                auto format = load_format(ctx.paths, o.format);
                if (!format) {
                    return tl::unexpected(format.error());
                }
                if (format->planner == FormatPlanner::Shorts) {
                    if (shorts_planned.insert(o.format).second) {
                        units.push_back({format->name, std::make_unique<ShortsPlanStage>(for_task, o.format)});
                    }
                } else {
                    units.push_back({output_label(ctx.paths, o), std::make_unique<PlanStage>(for_task, o.id)});
                }
            }
            return units;
        }));
    auto per_output = [render](const std::string& stage_name, auto make) {
        return std::make_unique<PerOutputStage>(stage_name, [render, make](const StageContext& ctx) -> Result<Units> {
            auto outputs = outputs_of(ctx, render);
            if (!outputs) {
                return tl::unexpected(outputs.error());
            }
            Units units;
            for (const auto& o : *outputs) {
                units.push_back({output_label(ctx.paths, o), make(o)});
            }
            return units;
        });
    };
    stages.push_back(per_output("music", [&s](const VideoOutput& o) -> std::unique_ptr<IStage> {
        return std::make_unique<MusicStage>(s.process, o.id);
    }));
    stages.push_back(per_output("render", [&s, render](const VideoOutput& o) -> std::unique_ptr<IStage> {
        RenderOptions one = render;
        one.format = o.id;
        return std::make_unique<RenderStage>(s.process, s.system, &s.gpu, one);
    }));
    // Thumbnails and YouTube text: for the main video only (Shorts take a frame and their title).
    stages.push_back(std::make_unique<ThumbnailStage>(s.process, for_task, ""));
    stages.push_back(std::make_unique<MetadataStage>(for_task, ""));
    stages.push_back(per_output("check", [&s, render](const VideoOutput& o) -> std::unique_ptr<IStage> {
        return std::make_unique<QualityStage>(s.process, QualityOptions{render.preview, o.id});
    }));
    return stages;
}

Result<QualityThresholds> footage_thresholds(const Paths& paths, const models::Project& project,
                                             const RenderOptions& render) {
    auto standard = load_quality_standard(paths.quality_file(),
                                          render.format.empty() ? project.format : format_of_output(render.format));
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
    Services services(paths, config, request.project);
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
    Services services(paths, config, project);
    const auto stages = make_stages(services, paths, config, render, footage);
    spdlog::logger quiet("status", std::make_shared<spdlog::sinks::null_sink_mt>());
    const StageContext ctx{paths, config, project, quiet, {}, {}};
    for (const auto& stage : stages) {
        states.push_back({std::string(stage->name()), stage->is_complete(ctx)});
    }
    return states;
}

}  // namespace tc
