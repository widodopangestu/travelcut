#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"

namespace tc::test {

// Unique temporary folder, removed (with contents) on destruction.
class TempDir {
public:
    TempDir() {
        static std::atomic<int> counter{0};
        std::random_device rd;
        path_ = std::filesystem::temp_directory_path() /
                ("travelcut-test-" + std::to_string(rd()) + "-" + std::to_string(counter++));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    TempDir& operator=(TempDir&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

inline void write_file(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

inline std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Process runner answering from a table keyed by program name; unknown programs are "not found".
class FakeProcessRunner final : public IProcessRunner {
public:
    using IProcessRunner::run;
    std::map<std::string, ProcessResult> programs;
    // Optional per-first-argument override, e.g. {"ffmpeg -encoders", ...}.
    std::map<std::string, ProcessResult> by_command;
    std::vector<std::vector<std::string>> calls;

    Result<ProcessResult> run(const std::vector<std::string>& argv, const ProcessOptions& /*options*/) override {
        calls.push_back(argv);
        std::string key = argv.front();
        for (std::size_t i = 1; i < argv.size(); ++i) {
            if (auto it = by_command.find(argv.front() + " " + argv[i]); it != by_command.end()) {
                return it->second;
            }
        }
        if (auto it = programs.find(key); it != programs.end()) {
            return it->second;
        }
        return make_error(ErrorCode::NotFound, "not found", key);
    }
};

class FakeHttpClient final : public IHttpClient {
public:
    std::map<std::string, HttpResponse> responses;  // url -> response; others fail to connect

    Result<HttpResponse> get(const std::string& url, std::chrono::milliseconds /*timeout*/) override {
        if (auto it = responses.find(url); it != responses.end()) {
            return it->second;
        }
        return make_error(ErrorCode::Network, "connection refused", url);
    }
};

class FakeSystemProbe final : public ISystemProbe {
public:
    std::optional<std::uint64_t> ram;
    std::optional<std::uint64_t> disk;

    [[nodiscard]] std::optional<std::uint64_t> total_ram_bytes() const override { return ram; }
    [[nodiscard]] std::optional<std::uint64_t> free_disk_bytes(const std::filesystem::path& /*path*/) const override {
        return disk;
    }
};

inline constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;

}  // namespace tc::test
