#pragma once

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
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

inline std::string join_lines(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& l : lines) {
        out += l + "\n";
    }
    return out;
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
    // Optional handler tried first; return std::nullopt to fall through to the tables.
    std::function<std::optional<Result<ProcessResult>>(const std::vector<std::string>&)> handler;

    Result<ProcessResult> run(const std::vector<std::string>& argv, const ProcessOptions& options) override {
        calls.push_back(argv);
        if (options.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "cancelled", argv.front());
        }
        auto result = lookup(argv);
        if (result && options.on_stdout_data) {
            // Replay in small chunks so frame assembly across chunk borders is exercised.
            constexpr std::size_t kChunk = 4093;
            for (std::size_t i = 0; i < result->out.size(); i += kChunk) {
                options.on_stdout_data(std::string_view(result->out).substr(i, kChunk));
            }
            result->out.clear();
        } else if (result && options.on_stdout_line) {
            std::size_t start = 0;
            const std::string& out = result->out;
            while (start < out.size()) {
                auto nl = out.find('\n', start);
                if (nl == std::string::npos) {
                    nl = out.size();
                }
                options.on_stdout_line(std::string_view(out).substr(start, nl - start));
                start = nl + 1;
            }
        }
        return result;
    }

private:
    Result<ProcessResult> lookup(const std::vector<std::string>& argv) {
        if (handler) {
            if (auto handled = handler(argv)) {
                return *handled;
            }
        }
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

    // POST answers, consumed in order per URL; an Error entry simulates a failed request.
    std::map<std::string, std::vector<Result<HttpResponse>>> post_queue;
    std::vector<std::pair<std::string, std::string>> posts;  // url, body

    Result<HttpResponse> get(const std::string& url, std::chrono::milliseconds /*timeout*/) override {
        if (auto it = responses.find(url); it != responses.end()) {
            return it->second;
        }
        return make_error(ErrorCode::Network, "connection refused", url);
    }

    Result<HttpResponse> post_json(const std::string& url, const std::string& body,
                                   std::chrono::milliseconds /*timeout*/, std::stop_token stop) override {
        posts.emplace_back(url, body);
        if (stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "cancelled", url);
        }
        auto it = post_queue.find(url);
        if (it == post_queue.end() || it->second.empty()) {
            return make_error(ErrorCode::Network, "connection refused", url);
        }
        auto next = it->second.front();
        it->second.erase(it->second.begin());
        return next;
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

// Compares an argument list with tests/golden/<name>.args (one argument per line).
// Run the tests with TC_UPDATE_GOLDEN=1 to (re)write the golden file after an intended change.
inline std::string golden_mismatch(const std::string& name, const std::vector<std::string>& args) {
    std::string actual;
    for (const auto& a : args) {
        actual += a + "\n";
    }
    const std::filesystem::path file = std::filesystem::path(TC_GOLDEN_DIR) / (name + ".args");
    if (const char* update = std::getenv("TC_UPDATE_GOLDEN"); update != nullptr && std::string(update) == "1") {
        write_file(file, actual);
        return {};
    }
    if (!std::filesystem::exists(file)) {
        return "golden file " + file.string() + " belum ada; jalankan test dengan TC_UPDATE_GOLDEN=1";
    }
    std::string expected = read_file(file);
    std::erase(expected, '\r');  // a Windows checkout may have converted line endings
    if (expected == actual) {
        return {};
    }
    return "berbeda dari " + file.string() + "\n--- diharapkan\n" + expected + "--- hasil\n" + actual;
}

inline constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;

}  // namespace tc::test
