#pragma once

#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include <spdlog/logger.h>

#include "core/Error.hpp"

namespace tc {

// Something holding GPU/CPU memory for AI models that can be asked to let go (Ollama).
class IModelReleaser {
public:
    IModelReleaser() = default;
    virtual ~IModelReleaser() = default;
    IModelReleaser(const IModelReleaser&) = delete;
    IModelReleaser& operator=(const IModelReleaser&) = delete;
    IModelReleaser(IModelReleaser&&) = delete;
    IModelReleaser& operator=(IModelReleaser&&) = delete;

    // Unloads every loaded model; returns their names.
    virtual Result<std::vector<std::string>> release_models() = 0;
};

// Heavy GPU jobs (transcription, render) run one at a time. Before such a job starts, the
// models Ollama keeps in memory are unloaded so the job gets the VRAM. Failure to reach Ollama
// is not an error: it may simply not be running.
class GpuScheduler {
public:
    explicit GpuScheduler(IModelReleaser* releaser = nullptr) : releaser_(releaser) {}

    std::unique_lock<std::mutex> acquire(std::string_view job, spdlog::logger& log);

private:
    std::mutex mutex_;
    IModelReleaser* releaser_;
};

}  // namespace tc
