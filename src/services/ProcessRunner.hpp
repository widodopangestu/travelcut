#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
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
