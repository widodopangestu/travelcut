#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "core/Error.hpp"

namespace tc {

struct ProcessResult {
    int exit_code{0};
    std::string out;
    std::string err;
};

struct ProcessOptions {
    std::chrono::milliseconds timeout{std::chrono::seconds(30)};
    std::optional<std::filesystem::path> working_dir;
    // Called for every complete stdout line (without the line ending) while the program runs,
    // e.g. to follow ffmpeg -progress pipe:1. stdout is still collected in ProcessResult::out.
    std::function<void(std::string_view)> on_stdout_line;
    // Called for every raw stdout chunk (binary-safe, e.g. ffmpeg -f rawvideo pipe:1). When set,
    // stdout is NOT collected in ProcessResult::out, so large outputs never sit in memory.
    std::function<void(std::string_view)> on_stdout_data;
    // When stop is requested the program is terminated and ErrorCode::Cancelled returned.
    std::stop_token stop;
    // Interactive programs (a text editor): stdin/stdout/stderr are the terminal's; nothing is
    // captured.
    bool inherit_stdio{false};

    static ProcessOptions with_timeout(std::chrono::milliseconds limit) {
        ProcessOptions options;
        options.timeout = limit;
        return options;
    }
};

// Runs an external program. Arguments are always a vector, never a shell string.
// A program that cannot be found yields ErrorCode::NotFound; a non-zero exit is NOT an error
// (callers inspect exit_code).
class IProcessRunner {
public:
    IProcessRunner() = default;
    virtual ~IProcessRunner() = default;
    IProcessRunner(const IProcessRunner&) = delete;
    IProcessRunner& operator=(const IProcessRunner&) = delete;
    IProcessRunner(IProcessRunner&&) = delete;
    IProcessRunner& operator=(IProcessRunner&&) = delete;

    virtual Result<ProcessResult> run(const std::vector<std::string>& argv, const ProcessOptions& options) = 0;
    Result<ProcessResult> run(const std::vector<std::string>& argv) { return run(argv, ProcessOptions{}); }
};

// Real implementation on top of reproc++. Logs the command line at debug level (--verbose).
class ReprocProcessRunner final : public IProcessRunner {
public:
    using IProcessRunner::run;
    Result<ProcessResult> run(const std::vector<std::string>& argv, const ProcessOptions& options) override;
};

}  // namespace tc
