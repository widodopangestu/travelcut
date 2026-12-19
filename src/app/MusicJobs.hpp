#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Paths.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Work of the Bank Musik that takes a while, one at a time on its own thread (not in the
// project job queue: songs belong to no project).
inline constexpr std::string_view kMusicImport = "impor";   // process music/inbox/
inline constexpr std::string_view kMusicRetag = "label";    // moods of one song by the AI
inline constexpr std::string_view kMusicSuggest = "saran";  // "Saran lagu yang perlu dicari"

struct MusicTask {
    std::string kind;
    std::string track;  // kMusicRetag only
};

struct MusicJobState {
    bool running{false};
    std::string kind;
    std::string track;
    double percent{0.0};
    std::string message;
    // The last finished task.
    std::string last_kind;
    bool last_ok{true};
    std::string last_message;
    std::string finished_at;
};

// Returns the Indonesian summary shown to the user.
using MusicExecutor =
    std::function<Result<std::string>(const MusicTask&, const ProgressCallback&, const std::stop_token&)>;

class MusicJobs {
public:
    // `inbox_ready` and `watch`: every `watch`, an idle worker imports the inbox when it has
    // songs that finished copying (0 = only on request).
    explicit MusicJobs(MusicExecutor executor, std::function<int()> inbox_ready = {},
                       std::chrono::milliseconds watch = std::chrono::milliseconds(0));
    ~MusicJobs();
    MusicJobs(const MusicJobs&) = delete;
    MusicJobs& operator=(const MusicJobs&) = delete;
    MusicJobs(MusicJobs&&) = delete;
    MusicJobs& operator=(MusicJobs&&) = delete;

    void start();
    // ErrorCode::Conflict while another task runs or waits.
    Result<void> submit(MusicTask task);
    [[nodiscard]] MusicJobState state() const;
    bool wait_idle(std::chrono::milliseconds timeout);

private:
    void work(const std::stop_token& stop);

    MusicExecutor executor_;
    std::function<int()> inbox_ready_;
    std::chrono::milliseconds watch_;
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::condition_variable idle_;
    std::optional<MusicTask> queued_;
    MusicJobState state_;
    std::jthread worker_;
};

// The real work: ffmpeg through reproc and the AI from config.llm.routing.
MusicExecutor make_music_executor(const Paths& paths, std::function<Result<Config>()> load_config);

}  // namespace tc
