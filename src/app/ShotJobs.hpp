#pragma once

#include <stop_token>
#include <string>
#include <string_view>

#include <spdlog/logger.h>

#include "core/Config.hpp"
#include "core/Paths.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Job kinds outside the main pipeline (Saran pengambilan footage).
inline constexpr std::string_view kShotListJob = "shotlist";
inline constexpr std::string_view kGapJob = "evaluasi";

struct ShotJobRequest {
    std::string project;
    std::string_view kind{kShotListJob};  // kShotListJob or kGapJob
    bool use_ai{true};
    bool wait_for_lock{false};  // server jobs wait; the CLI fails fast
};

// Makes the shot list (ShotPlanStage) or the footage evaluation (GapStage) with the real LLM
// providers while holding the project lock.
Result<void> run_shot_job(const Paths& paths, const Config& config, const ShotJobRequest& request, spdlog::logger& log,
                          const ProgressCallback& progress, const std::stop_token& stop);

}  // namespace tc
