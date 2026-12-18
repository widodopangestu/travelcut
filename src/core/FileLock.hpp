#pragma once

#include <chrono>
#include <filesystem>
#include <stop_token>

#include "core/Error.hpp"

namespace tc {

// An exclusive advisory lock on a file, shared between processes (flock on POSIX, LockFileEx on
// Windows). Released when the object is destroyed or the process ends, even after a crash.
// Used so the CLI and the server never work on the same project, or the GPU, at the same time.
class FileLock {
public:
    FileLock() = default;
    ~FileLock();
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    FileLock(FileLock&& other) noexcept;
    FileLock& operator=(FileLock&& other) noexcept;

    // Returns ErrorCode::Conflict when another holder has the lock.
    static Result<FileLock> try_lock(const std::filesystem::path& file);

    // Waits until the lock is free (polling), or returns ErrorCode::Cancelled when `stop` is
    // requested. `on_wait` is called once when the lock is busy.
    template <class OnWait>
    static Result<FileLock> lock(const std::filesystem::path& file, const std::stop_token& stop,
                                 const OnWait& on_wait) {
        bool told = false;
        for (;;) {
            auto lock = try_lock(file);
            if (lock || lock.error().code != ErrorCode::Conflict) {
                return lock;
            }
            if (!told) {
                on_wait();
                told = true;
            }
            if (stop.stop_requested()) {
                return make_error(ErrorCode::Cancelled, "Dibatalkan saat menunggu giliran.");
            }
            sleep_poll();
        }
    }

    [[nodiscard]] bool held() const;

private:
    static void sleep_poll();
    void release() noexcept;

#if defined(_WIN32)
    void* handle_{nullptr};
#else
    int fd_{-1};
#endif
};

}  // namespace tc
