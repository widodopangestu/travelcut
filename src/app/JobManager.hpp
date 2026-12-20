#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Sent to WebSocket clients: {type, project, job_id, stage, status, percent, message, timestamp}.
// type "job" = the job's status changed, "progress" = it is running.
struct JobEvent {
    std::string type;
    models::Job job;
    std::string timestamp;

    [[nodiscard]] nlohmann::json to_json() const;
};

using JobExecutor =
    std::function<Result<void>(const models::Job& job, const ProgressCallback& progress, const std::stop_token& stop)>;
using JobListener = std::function<void(const JobEvent&)>;

// Finished jobs kept per project in jobs.json.
inline constexpr std::size_t kKeptFinishedJobs = 50;

// Runs heavy work one job at a time on a single worker thread. Every change is written to
// work/<project>/jobs.json, so after a restart queued jobs (and the job that was running, which
// resumes where its stages stopped) run again.
class JobManager {
public:
    JobManager(const Paths& paths, JobExecutor executor);
    ~JobManager();
    JobManager(const JobManager&) = delete;
    JobManager& operator=(const JobManager&) = delete;
    JobManager(JobManager&&) = delete;
    JobManager& operator=(JobManager&&) = delete;

    // Called on the worker thread (and by submit/cancel), never while a lock is held.
    void set_listener(JobListener listener);

    // Loads jobs.json of every project, re-queues interrupted jobs and starts the worker.
    void start();

    // Queues a job (id, status and times are filled in). ErrorCode::Conflict when the project
    // already has a queued or running job.
    Result<models::Job> submit(models::Job job);

    // A queued job is cancelled at once; a running job is asked to stop and becomes
    // "dibatalkan" when its stage notices.
    Result<models::Job> cancel(const std::string& id);

    // Paste mode: the project's latest job that waits for Claude's answer runs again (its
    // finished stages are skipped). NotFound when no job waits; Conflict when another job is active.
    Result<models::Job> resume_waiting(const std::string& project);

    [[nodiscard]] std::vector<models::Job> list(const std::optional<std::string>& project = std::nullopt) const;
    [[nodiscard]] std::optional<models::Job> find(const std::string& id) const;
    [[nodiscard]] std::optional<models::Job> active_for(const std::string& project) const;

    // For tests and shutdown: waits until nothing is queued or running.
    bool wait_idle(std::chrono::milliseconds timeout);

private:
    void work(const std::stop_token& stop);
    void run_one(const std::string& id);
    models::Job* locate(const std::string& id);
    [[nodiscard]] const models::Job* locate(const std::string& id) const;
    void persist(const std::string& project);
    void emit(const std::string& type, const models::Job& job);

    const Paths& paths_;
    JobExecutor executor_;
    JobListener listener_;

    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::condition_variable idle_;
    std::map<std::string, models::JobList> lists_;  // per project
    std::deque<std::string> queue_;
    std::optional<std::string> running_;
    std::stop_source running_stop_;
    bool shutting_down_{false};
    unsigned counter_{0};
    std::jthread worker_;
};

}  // namespace tc
