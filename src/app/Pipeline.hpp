#pragma once

#include <stop_token>
#include <string>
#include <vector>

#include <spdlog/logger.h>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/FileLock.hpp"
#include "core/Paths.hpp"
#include "stages/IStage.hpp"
#include "stages/RenderStage.hpp"
#include "stages/StageRunner.hpp"

namespace tc {

// Names of the pipeline stages in this version, in order.
std::vector<std::string> pipeline_stage_names();

struct PipelineRequest {
    std::string project;
    RunOptions run;
    RenderOptions render;
    // Server jobs wait while another TravelCut program holds the project; the CLI fails fast.
    bool wait_for_lock{false};
};

// Takes work/<project>/.lock so the CLI and the server never process one project at the same
// time. ErrorCode::Conflict when another TravelCut program is busy with it.
Result<FileLock> lock_project(const Paths& paths, const std::string& project);

// Like lock_project, but waits (reporting "Menunggu …" once through `progress`) until the
// other program is done, or returns ErrorCode::Cancelled when `stop` is requested.
Result<FileLock> wait_project_lock(const Paths& paths, const std::string& project, const ProgressCallback& progress,
                                   const std::stop_token& stop);

// Runs the pipeline with the real tools (ffmpeg, whisper.cpp, Ollama, magick) while holding the
// project lock. GPU work waits for <DATA>/gpu.lock, shared with every TravelCut process.
Result<RunSummary> run_pipeline(const Paths& paths, const Config& config, const PipelineRequest& request,
                                spdlog::logger& log, const ProgressCallback& progress, const std::stop_token& stop);

struct StageState {
    std::string name;
    bool done{false};
};

// Which stages already have a valid result (the same test the pipeline uses to skip them).
std::vector<StageState> stage_states(const Paths& paths, const Config& config, const std::string& project,
                                     const RenderOptions& render);

}  // namespace tc
