#pragma once

#include <functional>
#include <stop_token>
#include <string>
#include <string_view>

#include <spdlog/logger.h>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Paths.hpp"

namespace tc {

struct StageProgress {
    std::string stage;
    double percent{0.0};  // 0..100
    std::string message;  // Indonesian, shown to the user
};

using ProgressCallback = std::function<void(const StageProgress&)>;

struct StageContext {
    const Paths& paths;
    const Config& config;
    std::string project;
    spdlog::logger& log;
    ProgressCallback progress;
    std::stop_token stop;
    // Set by StageRunner for the stage named in --from: ignore earlier results of this stage
    // and start over (otherwise stages resume where they stopped).
    bool fresh{false};

    void report(std::string_view stage, double percent, std::string message) const {
        if (progress) {
            progress(StageProgress{std::string(stage), percent, std::move(message)});
        }
    }
};

// A pipeline stage. It reads earlier results and writes its own to work/<project>/ so the
// pipeline can resume. It must check ctx.stop regularly and return ErrorCode::Cancelled.
class IStage {
public:
    IStage() = default;
    virtual ~IStage() = default;
    IStage(const IStage&) = delete;
    IStage& operator=(const IStage&) = delete;
    IStage(IStage&&) = delete;
    IStage& operator=(IStage&&) = delete;

    [[nodiscard]] virtual std::string_view name() const = 0;
    // True when this stage's output already exists and is valid, so it can be skipped.
    [[nodiscard]] virtual bool is_complete(const StageContext& ctx) const = 0;
    virtual Result<void> run(StageContext& ctx) = 0;
};

}  // namespace tc
