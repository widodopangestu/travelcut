#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

TEST_CASE("reproc runner captures output and exit code", "[process]") {
    ReprocProcessRunner runner;
    auto r = runner.run({TC_CMAKE_COMMAND, "--version"});
    REQUIRE(r.has_value());
    CHECK(r->exit_code == 0);
    CHECK(r->out.find("cmake version") != std::string::npos);

    r = runner.run({TC_CMAKE_COMMAND, "-E", "false"});
    REQUIRE(r.has_value());
    CHECK(r->exit_code != 0);
}

// Regression: reproc sends stderr to the parent by default, so ffmpeg's error messages and
// loudnorm's measurements were lost (printed on the terminal instead).
TEST_CASE("stderr is captured, not printed", "[process]") {
    ReprocProcessRunner runner;
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "cat", "tidak-ada-file-ini.txt"});
    REQUIRE(r.has_value());
    CHECK(r->exit_code != 0);
    CHECK(r->err.find("tidak-ada-file-ini.txt") != std::string::npos);

    std::vector<std::string> lines;
    ProcessOptions options;
    options.on_stdout_line = [&](std::string_view line) { lines.emplace_back(line); };
    r = runner.run({TC_CMAKE_COMMAND, "-E", "cat", "tidak-ada-file-ini.txt"}, options);
    REQUIRE(r.has_value());
    CHECK(r->err.find("tidak-ada-file-ini.txt") != std::string::npos);
}

TEST_CASE("arguments are passed verbatim, never through a shell", "[process]") {
    ReprocProcessRunner runner;
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "echo", "a b", "$HOME", "; rm -rf /"});
    REQUIRE(r.has_value());
    CHECK(r->out == "a b $HOME ; rm -rf /\n");
}

TEST_CASE("working directory option", "[process]") {
    test::TempDir dir;
    ReprocProcessRunner runner;
    auto options = ProcessOptions::with_timeout(std::chrono::seconds(10));
    options.working_dir = dir.path();
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "touch", "made-here"}, options);
    REQUIRE(r.has_value());
    CHECK(std::filesystem::exists(dir.path() / "made-here"));
}

TEST_CASE("missing program and empty argv are errors", "[process]") {
    ReprocProcessRunner runner;
    auto r = runner.run({"travelcut-program-yang-tidak-ada"});
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::NotFound);
    auto empty = runner.run(std::vector<std::string>{});
    REQUIRE_FALSE(empty);
    CHECK(empty.error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("slow programs time out", "[process]") {
    ReprocProcessRunner runner;
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "sleep", "5"},
                        ProcessOptions::with_timeout(std::chrono::milliseconds(300)));
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::Timeout);
}

TEST_CASE("http client reports refused connections", "[http]") {
    CprHttpClient http;
    auto r = http.get("http://127.0.0.1:1/api/version", std::chrono::seconds(2));
    REQUIRE_FALSE(r);
    CHECK((r.error().code == ErrorCode::Network || r.error().code == ErrorCode::Timeout));
}

TEST_CASE("system probe reads RAM and disk", "[system]") {
    const SystemProbe probe;
    REQUIRE(probe.total_ram_bytes().has_value());
    CHECK(*probe.total_ram_bytes() > 0);
    REQUIRE(probe.free_disk_bytes(std::filesystem::temp_directory_path()).has_value());
    CHECK_FALSE(probe.free_disk_bytes("/surely/not/a/real/path/xyz").has_value());
}

TEST_CASE("stdout lines are delivered while the program runs", "[process]") {
    test::TempDir dir;
    test::write_file(dir.path() / "lines.txt", "satu\r\ndua\ntiga");
    ReprocProcessRunner runner;
    std::vector<std::string> lines;
    auto options = ProcessOptions::with_timeout(std::chrono::seconds(10));
    options.on_stdout_line = [&](std::string_view line) { lines.emplace_back(line); };
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "cat", (dir.path() / "lines.txt").string()}, options);
    REQUIRE(r.has_value());
    CHECK(lines == std::vector<std::string>{"satu", "dua", "tiga"});
    CHECK(r->out == "satu\r\ndua\ntiga");
}

TEST_CASE("a running program is stopped when cancellation is requested", "[process]") {
    ReprocProcessRunner runner;
    std::stop_source stop;
    auto options = ProcessOptions::with_timeout(std::chrono::seconds(30));
    options.stop = stop.get_token();
    std::jthread canceller([&stop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        stop.request_stop();
    });
    const auto started = std::chrono::steady_clock::now();
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "sleep", "20"}, options);
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::Cancelled);
    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(10));
}
