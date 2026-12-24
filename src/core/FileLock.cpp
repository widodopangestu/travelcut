#include "core/FileLock.hpp"

#include <system_error>
#include <thread>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace tc {

namespace {
constexpr auto kPollInterval = std::chrono::milliseconds(250);
}  // namespace

FileLock::~FileLock() {
    release();
}

FileLock::FileLock(FileLock&& other) noexcept {
#if defined(_WIN32)
    handle_ = std::exchange(other.handle_, nullptr);
#else
    fd_ = std::exchange(other.fd_, -1);
#endif
}

FileLock& FileLock::operator=(FileLock&& other) noexcept {
    if (this != &other) {
        release();
#if defined(_WIN32)
        handle_ = std::exchange(other.handle_, nullptr);
#else
        fd_ = std::exchange(other.fd_, -1);
#endif
    }
    return *this;
}

bool FileLock::held() const {
#if defined(_WIN32)
    return handle_ != nullptr;
#else
    return fd_ >= 0;
#endif
}

void FileLock::sleep_poll() {
    std::this_thread::sleep_for(kPollInterval);
}

Result<FileLock> FileLock::try_lock(const fs::path& file) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    FileLock lock;
#if defined(_WIN32)
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return make_error(ErrorCode::Io, "File kunci " + file.filename().string() + " tidak bisa dibuat.",
                          file.string());
    }
    OVERLAPPED overlapped{};
    if (LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &overlapped) == 0) {
        CloseHandle(h);
        return make_error(ErrorCode::Conflict, "Sedang dipakai oleh proses lain.", file.string());
    }
    lock.handle_ = h;
#else
    const int fd =
        ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);  // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (fd < 0) {
        return make_error(ErrorCode::Io, "File kunci " + file.filename().string() + " tidak bisa dibuat.",
                          file.string());
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return make_error(ErrorCode::Conflict, "Sedang dipakai oleh proses lain.", file.string());
    }
    lock.fd_ = fd;
#endif
    return lock;
}

void FileLock::release() noexcept {
#if defined(_WIN32)
    if (handle_ != nullptr) {
        OVERLAPPED overlapped{};
        UnlockFileEx(handle_, 0, 1, 0, &overlapped);
        CloseHandle(handle_);
        handle_ = nullptr;
    }
#else
    if (fd_ >= 0) {
        ::flock(fd_, LOCK_UN);
        ::close(fd_);
        fd_ = -1;
    }
#endif
}

}  // namespace tc
