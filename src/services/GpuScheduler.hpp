#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include <spdlog/logger.h>

#include "core/Error.hpp"
#include "core/FileLock.hpp"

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

// The right to use the GPU; released when destroyed (or with reset()).
struct GpuSlot {
    std::unique_lock<std::mutex> local;  // other jobs of this process
    FileLock shared;                     // other TravelCut processes (CLI and server)

    [[nodiscard]] bool owns_lock() const { return local.owns_lock(); }
    void reset() {
        shared = FileLock{};
        if (local.owns_lock()) {
            local.unlock();
        }
    }
};

// Heavy GPU jobs (transcription, render) run one at a time, also across processes when a lock
// file is given (<DATA>/gpu.lock). Before such a job starts, the models Ollama keeps in memory
// are unloaded so the job gets the VRAM. Failure to reach Ollama is not an error: it may simply
// not be running.
class GpuScheduler {
public:
    explicit GpuScheduler(IModelReleaser* releaser = nullptr, std::optional<std::filesystem::path> lock_file = {})
        : releaser_(releaser), lock_file_(std::move(lock_file)) {}

    // Waits for the slot; ErrorCode::Cancelled when `stop` is requested while waiting for
    // another process.
    Result<GpuSlot> acquire(std::string_view job, spdlog::logger& log, const std::stop_token& stop = {});

private:
    std::mutex mutex_;
    IModelReleaser* releaser_;
    std::optional<std::filesystem::path> lock_file_;
};

}  // namespace tc
