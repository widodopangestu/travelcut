#include "app/JobManager.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include <spdlog/spdlog.h>

#include "core/Document.hpp"
#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr auto kSaveInterval = std::chrono::seconds(2);
constexpr double kPercentStep = 1.0;  // progress events: at least every whole percent

bool active(const models::Job& job) {
    return job.status == models::JobStatus::Queued || job.status == models::JobStatus::Running;
}

std::string jobs_file_name() {
    return std::string(models::DocumentTraits<models::JobList>::file_name);
}

// Keeps queued/running jobs and the newest finished ones.
void trim(models::JobList& list) {
    std::size_t finished = 0;
    for (const auto& job : list.jobs) {
        if (!active(job)) {
            ++finished;
        }
    }
    if (finished <= kKeptFinishedJobs) {
        return;
    }
    std::size_t to_drop = finished - kKeptFinishedJobs;
    std::erase_if(list.jobs, [&to_drop](const models::Job& j) {
        if (to_drop > 0 && !active(j)) {
            --to_drop;
            return true;
        }
        return false;
    });
}

}  // namespace

nlohmann::json JobEvent::to_json() const {
    return {{"type", type},           {"project", job.project},
            {"job_id", job.id},       {"stage", job.current_stage.empty() ? job.stage : job.current_stage},
            {"job_stage", job.stage}, {"status", job.status},
            {"percent", job.percent}, {"message", job.message},
            {"timestamp", timestamp}};
}

JobManager::JobManager(const Paths& paths, JobExecutor executor) : paths_(paths), executor_(std::move(executor)) {}

JobManager::~JobManager() {
    {
        const std::scoped_lock lock(mutex_);
        shutting_down_ = true;
        running_stop_.request_stop();
    }
    worker_.request_stop();
    wake_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void JobManager::set_listener(JobListener listener) {
    const std::scoped_lock lock(mutex_);
    listener_ = std::move(listener);
}

void JobManager::start() {
    std::vector<models::Job> pending;
    {
        const std::scoped_lock lock(mutex_);
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(paths_.work_dir(), ec)) {
            const auto file = entry.path() / jobs_file_name();
            if (!entry.is_directory(ec) || !fs::exists(file, ec)) {
                continue;
            }
            auto list = load_document<models::JobList>(file);
            if (!list) {
                spdlog::warn("{} tidak bisa dibaca: {}", file.string(), list.error().message);
                continue;
            }
            const auto project = entry.path().filename().string();
            bool changed = false;
            for (auto& job : list->jobs) {
                if (job.status == models::JobStatus::Running) {
                    // Stages resume where they stopped, so the interrupted job simply runs again.
                    job.status = models::JobStatus::Queued;
                    job.percent = 0.0;
                    job.message = "Dilanjutkan setelah server dimulai ulang";
                    changed = true;
                }
                if (job.status == models::JobStatus::Queued) {
                    pending.push_back(job);
                }
            }
            lists_[project] = std::move(*list);
            if (changed) {
                persist(project);
            }
        }
        std::ranges::stable_sort(pending, {}, &models::Job::created_at);
        for (const auto& job : pending) {
            queue_.push_back(job.id);
        }
    }
    if (!pending.empty()) {
        spdlog::info("{} pekerjaan dari sesi sebelumnya dilanjutkan.", pending.size());
    }
    worker_ = std::jthread([this](const std::stop_token& stop) { work(stop); });
}

Result<models::Job> JobManager::submit(models::Job job) {
    {
        const std::scoped_lock lock(mutex_);
        auto& list = lists_[job.project];
        if (const auto it = std::ranges::find_if(list.jobs, active); it != list.jobs.end()) {
            return make_error(ErrorCode::Conflict,
                              std::format("Proyek {} sedang menjalankan {} ({}). Tunggu sampai selesai atau batalkan "
                                          "dulu.",
                                          job.project, it->stage, nlohmann::json(it->status).get<std::string>()),
                              it->id);
        }
        const auto now = now_iso8601_utc();
        std::string stamp;
        for (const char c : now) {
            if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
                stamp += c;
            }
        }
        job.id = std::format("job-{}-{}", stamp, ++counter_);
        job.status = models::JobStatus::Queued;
        job.created_at = now;
        job.started_at.reset();
        job.finished_at.reset();
        job.percent = 0.0;
        job.message = "Menunggu giliran";
        job.current_stage.clear();
        job.error_detail.reset();
        list.jobs.push_back(job);
        queue_.push_back(job.id);
        persist(job.project);
    }
    emit("job", job);
    wake_.notify_all();
    return job;
}

Result<models::Job> JobManager::cancel(const std::string& id) {
    models::Job snapshot;
    {
        const std::scoped_lock lock(mutex_);
        auto* job = locate(id);
        if (job == nullptr) {
            return make_error(ErrorCode::NotFound, "Pekerjaan " + id + " tidak ditemukan.");
        }
        if (!active(*job)) {
            return make_error(ErrorCode::Conflict, "Pekerjaan " + id + " sudah selesai; tidak ada yang dibatalkan.");
        }
        if (job->status == models::JobStatus::Queued) {
            job->status = models::JobStatus::Cancelled;
            job->finished_at = now_iso8601_utc();
            job->message = "Dibatalkan sebelum dimulai";
            std::erase(queue_, id);
            persist(job->project);
        } else {
            running_stop_.request_stop();
            job->message = "Membatalkan…";
        }
        snapshot = *job;
    }
    emit("job", snapshot);
    idle_.notify_all();
    return snapshot;
}

Result<models::Job> JobManager::resume_waiting(const std::string& project) {
    models::Job snapshot;
    {
        const std::scoped_lock lock(mutex_);
        auto& list = lists_[project];
        if (const auto it = std::ranges::find_if(list.jobs, active); it != list.jobs.end()) {
            return make_error(ErrorCode::Conflict,
                              std::format("Proyek {} sedang menjalankan {}. Pipeline dilanjutkan setelah itu selesai; "
                                          "jalankan lagi dari halaman Pipeline.",
                                          project, it->stage),
                              it->id);
        }
        models::Job* waiting = nullptr;
        for (auto& job : list.jobs) {
            if (job.status == models::JobStatus::Waiting &&
                (waiting == nullptr || job.created_at >= waiting->created_at)) {
                waiting = &job;
            }
        }
        if (waiting == nullptr) {
            return make_error(ErrorCode::NotFound,
                              "Tidak ada pekerjaan proyek " + project + " yang menunggu jawaban Claude.");
        }
        waiting->status = models::JobStatus::Queued;
        waiting->finished_at.reset();
        waiting->error_detail.reset();
        waiting->message = "Dilanjutkan setelah jawaban Claude";
        queue_.push_back(waiting->id);
        persist(project);
        snapshot = *waiting;
    }
    emit("job", snapshot);
    wake_.notify_all();
    return snapshot;
}

std::vector<models::Job> JobManager::list(const std::optional<std::string>& project) const {
    const std::scoped_lock lock(mutex_);
    std::vector<models::Job> out;
    for (const auto& [name, list] : lists_) {
        if (project && name != *project) {
            continue;
        }
        out.insert(out.end(), list.jobs.begin(), list.jobs.end());
    }
    std::ranges::stable_sort(out, std::ranges::greater{}, &models::Job::created_at);
    return out;
}

std::optional<models::Job> JobManager::find(const std::string& id) const {
    const std::scoped_lock lock(mutex_);
    const auto* job = locate(id);
    return job != nullptr ? std::optional<models::Job>(*job) : std::nullopt;
}

std::optional<models::Job> JobManager::active_for(const std::string& project) const {
    const std::scoped_lock lock(mutex_);
    const auto it = lists_.find(project);
    if (it == lists_.end()) {
        return std::nullopt;
    }
    const auto job = std::ranges::find_if(it->second.jobs, active);
    return job != it->second.jobs.end() ? std::optional<models::Job>(*job) : std::nullopt;
}

bool JobManager::wait_idle(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    return idle_.wait_for(lock, timeout, [this] { return queue_.empty() && !running_; });
}

models::Job* JobManager::locate(const std::string& id) {
    for (auto& [name, list] : lists_) {
        for (auto& job : list.jobs) {
            if (job.id == id) {
                return &job;
            }
        }
    }
    return nullptr;
}

const models::Job* JobManager::locate(const std::string& id) const {
    return const_cast<JobManager*>(this)->locate(id);  // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

void JobManager::persist(const std::string& project) {
    auto& list = lists_[project];
    trim(list);
    const auto dir = paths_.project_dir(project);
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        return;  // project deleted or archived meanwhile
    }
    if (auto saved = save_document(dir / jobs_file_name(), list); !saved) {
        spdlog::warn("jobs.json proyek {} tidak tersimpan: {}", project, saved.error().message);
    }
}

void JobManager::emit(const std::string& type, const models::Job& job) {
    JobListener listener;
    {
        const std::scoped_lock lock(mutex_);
        listener = listener_;
    }
    if (listener) {
        listener(JobEvent{type, job, now_iso8601_utc()});
    }
}

void JobManager::work(const std::stop_token& stop) {
    for (;;) {
        std::string id;
        {
            std::unique_lock lock(mutex_);
            idle_.notify_all();
            wake_.wait(lock, stop, [this] { return !queue_.empty(); });
            if (stop.stop_requested() || shutting_down_) {
                return;
            }
            id = queue_.front();
            queue_.pop_front();
            running_ = id;  // set together with the pop so wait_idle() never sees a gap
        }
        run_one(id);
    }
}

void JobManager::run_one(const std::string& id) {
    models::Job snapshot;
    std::stop_token stop;
    {
        const std::scoped_lock lock(mutex_);
        auto* job = locate(id);
        if (job == nullptr || job->status != models::JobStatus::Queued) {
            running_.reset();
            idle_.notify_all();
            return;
        }
        job->status = models::JobStatus::Running;
        job->started_at = now_iso8601_utc();
        job->finished_at.reset();
        job->percent = 0.0;
        job->message = "Dimulai";
        running_stop_ = std::stop_source();
        if (shutting_down_) {
            running_stop_.request_stop();
        }
        stop = running_stop_.get_token();
        persist(job->project);
        snapshot = *job;
    }
    emit("job", snapshot);

    auto last_save = std::chrono::steady_clock::now();
    double last_percent = -kPercentStep;
    std::string last_message;
    const ProgressCallback progress = [&](const StageProgress& p) {
        models::Job copy;
        {
            const std::scoped_lock lock(mutex_);
            auto* job = locate(id);
            if (job == nullptr) {
                return;
            }
            if (!p.stage.empty()) {  // "" = a message without a new stage (e.g. waiting)
                job->current_stage = p.stage;
            }
            job->percent = std::clamp(p.percent, 0.0, 100.0);  // NOLINT(readability-magic-numbers)
            job->message = p.message;
            const auto now = std::chrono::steady_clock::now();
            if (now - last_save >= kSaveInterval) {
                persist(job->project);
                last_save = now;
            }
            if (std::abs(job->percent - last_percent) < kPercentStep && job->message == last_message) {
                return;
            }
            last_percent = job->percent;
            last_message = job->message;
            copy = *job;
        }
        emit("progress", copy);
    };

    Result<void> result = make_error(ErrorCode::Internal, "Pekerjaan berhenti tanpa hasil.");
    try {
        result = executor_(snapshot, progress, stop);
    } catch (const std::exception& e) {
        result = make_error(ErrorCode::Internal, "Terjadi kesalahan tak terduga. Lihat log proyek.", e.what());
    }

    {
        const std::scoped_lock lock(mutex_);
        auto* job = locate(id);
        running_.reset();
        if (job == nullptr) {
            return;
        }
        if (result) {
            job->status = models::JobStatus::Done;
            job->percent = 100.0;  // NOLINT(readability-magic-numbers)
            job->message = "Selesai";
            job->finished_at = now_iso8601_utc();
        } else if (result.error().code == ErrorCode::Cancelled && shutting_down_) {
            job->status = models::JobStatus::Queued;
            job->message = "Dihentikan karena server berhenti; dilanjutkan saat server jalan lagi";
        } else if (result.error().code == ErrorCode::AwaitingAnswer) {
            job->status = models::JobStatus::Waiting;
            job->message = result.error().message;
            job->finished_at = now_iso8601_utc();
        } else if (result.error().code == ErrorCode::Cancelled) {
            job->status = models::JobStatus::Cancelled;
            job->message = "Dibatalkan. Hasil yang sudah selesai tetap tersimpan.";
            job->finished_at = now_iso8601_utc();
        } else {
            job->status = models::JobStatus::Failed;
            job->message = result.error().message;
            if (!result.error().detail.empty()) {
                job->error_detail = result.error().detail;
            }
            job->finished_at = now_iso8601_utc();
        }
        persist(job->project);
        snapshot = *job;
    }
    emit("job", snapshot);
    idle_.notify_all();
}

}  // namespace tc
