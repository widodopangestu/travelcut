#include "app/MusicJobs.hpp"

#include <format>

#include "app/MusicBank.hpp"
#include "core/TimeUtil.hpp"
#include "services/HttpClient.hpp"
#include "services/llm/LlmCall.hpp"

namespace tc {

MusicJobs::MusicJobs(MusicExecutor executor, std::function<int()> inbox_ready, std::chrono::milliseconds watch)
    : executor_(std::move(executor)), inbox_ready_(std::move(inbox_ready)), watch_(watch) {}

MusicJobs::~MusicJobs() {
    if (worker_.joinable()) {
        worker_.request_stop();
        wake_.notify_all();
        worker_.join();
    }
}

void MusicJobs::start() {
    worker_ = std::jthread([this](const std::stop_token& stop) { work(stop); });
}

Result<void> MusicJobs::submit(MusicTask task) {
    {
        const std::scoped_lock lock(mutex_);
        if (state_.running || queued_) {
            return make_error(ErrorCode::Conflict, "Bank Musik sedang bekerja (" +
                                                       (state_.running ? state_.kind : queued_->kind) +
                                                       "). Tunggu sampai selesai, lalu coba lagi.");
        }
        queued_ = std::move(task);
    }
    wake_.notify_all();
    return {};
}

MusicJobState MusicJobs::state() const {
    const std::scoped_lock lock(mutex_);
    auto s = state_;
    if (queued_ && !s.running) {
        s.running = true;
        s.kind = queued_->kind;
        s.track = queued_->track;
        s.message = "Menunggu giliran…";
    }
    return s;
}

bool MusicJobs::wait_idle(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    return idle_.wait_for(lock, timeout, [this] { return !state_.running && !queued_; });
}

void MusicJobs::work(const std::stop_token& stop) {
    while (!stop.stop_requested()) {
        MusicTask task;
        {
            std::unique_lock lock(mutex_);
            const auto ready = [this] { return queued_.has_value(); };
            if (watch_.count() > 0) {
                wake_.wait_for(lock, stop, watch_, ready);
            } else {
                wake_.wait(lock, stop, ready);
            }
            if (stop.stop_requested()) {
                return;
            }
            if (!queued_) {
                // Watching the inbox: import songs that finished copying.
                lock.unlock();
                const bool has_songs = inbox_ready_ && inbox_ready_() > 0;
                lock.lock();
                if (!has_songs || queued_) {
                    continue;
                }
                queued_ = MusicTask{std::string(kMusicImport), ""};
            }
            task = std::move(*queued_);
            queued_.reset();
            state_.running = true;
            state_.kind = task.kind;
            state_.track = task.track;
            state_.percent = 0.0;
            state_.message = "";
        }
        const ProgressCallback progress = [this](const StageProgress& p) {
            const std::scoped_lock lock(mutex_);
            state_.percent = p.percent;
            state_.message = p.message;
        };
        auto result = executor_
                          ? executor_(task, progress, stop)
                          : Result<std::string>(tl::unexpected(Error{ErrorCode::Internal, "Tidak ada pekerja.", ""}));
        {
            const std::scoped_lock lock(mutex_);
            state_.running = false;
            state_.percent = 0.0;
            state_.message.clear();
            state_.last_kind = task.kind;
            state_.last_ok = result.has_value();
            state_.last_message = result ? *result : result.error().message;
            state_.finished_at = now_iso8601_utc();
        }
        idle_.notify_all();
    }
}

MusicExecutor make_music_executor(const Paths& paths, std::function<Result<Config>()> load_config) {
    return [&paths, load_config = std::move(load_config)](const MusicTask& task, const ProgressCallback& progress,
                                                          const std::stop_token& stop) -> Result<std::string> {
        auto config = load_config();
        if (!config) {
            return tl::unexpected(config.error());
        }
        ReprocProcessRunner process;
        CprHttpClient http;
        LlmProviders llm(*config, http);
        const LlmProviderFactory for_task = [&llm](std::string_view t) { return llm.for_task(t); };
        if (task.kind == kMusicImport) {
            MusicBankDeps deps{process, for_task};
            auto report = import_music(paths, *config, deps, progress, stop);
            if (!report) {
                return tl::unexpected(report.error());
            }
            auto text = report->summary();
            if (!report->ai_problems.empty()) {
                text += " Sebagian mood diberi dari pengukuran saja karena AI belum bisa dipakai.";
            }
            return text;
        }
        if (task.kind == kMusicRetag) {
            auto track = retag_track(paths, *config, for_task, task.track, stop);
            if (!track) {
                return tl::unexpected(track.error());
            }
            return std::format("Mood \"{}\" diperbarui oleh AI.", track->title);
        }
        if (task.kind == kMusicSuggest) {
            auto list = suggest_songs(paths, *config, for_task, stop);
            if (!list) {
                return tl::unexpected(list.error());
            }
            if (list->items.empty()) {
                return std::string("Stok lagu sudah cukup untuk semua mood.");
            }
            return std::format(
                "{} saran lagu{}.", list->items.size(),
                list->made_by == models::TagOrigin::Ai ? " dari AI" : " dari daftar mood (AI belum bisa dipakai)");
        }
        return make_error(ErrorCode::InvalidArgument, "Pekerjaan Bank Musik \"" + task.kind + "\" tidak dikenal.");
    };
}

}  // namespace tc
