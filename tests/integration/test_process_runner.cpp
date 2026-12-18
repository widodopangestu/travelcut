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

TEST_CASE("arguments are passed verbatim, never through a shell", "[process]") {
    ReprocProcessRunner runner;
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "echo", "a b", "$HOME", "; rm -rf /"});
    REQUIRE(r.has_value());
    CHECK(r->out == "a b $HOME ; rm -rf /\n");
}

TEST_CASE("working directory option", "[process]") {
    test::TempDir dir;
    ReprocProcessRunner runner;
    auto r = runner.run({TC_CMAKE_COMMAND, "-E", "touch", "made-here"},
                        ProcessOptions{std::chrono::seconds(10), dir.path()});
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
                        ProcessOptions{std::chrono::milliseconds(300), std::nullopt});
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
