// Runs doctor against the real machine. Requires ffmpeg on PATH (installed in CI); Ollama,
// GPU and models may be absent, so only checks that must work everywhere are asserted.

#include <catch2/catch_test_macros.hpp>

#include "core/Config.hpp"
#include "core/Doctor.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

TEST_CASE("doctor finds the real ffmpeg and ffprobe", "[doctor]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    REQUIRE(paths.ensure_layout().has_value());
    auto config = load_config(paths.config_file());
    REQUIRE(config.has_value());
    config->ollama.url = "http://127.0.0.1:1";  // never touch a real Ollama from tests

    ReprocProcessRunner process;
    CprHttpClient http;
    const SystemProbe system;
    const auto report = run_doctor(*config, paths, DoctorDeps{process, http, system});

    for (const auto& c : report.checks) {
        UNSCOPED_INFO(c.id << " " << c.detail);
    }
    CHECK(report.find("data_dir")->level == CheckLevel::Ok);
    CHECK(report.find("ffmpeg")->level == CheckLevel::Ok);
    CHECK(report.find("ffprobe")->level == CheckLevel::Ok);
    CHECK(report.find("ollama")->level == CheckLevel::Fail);
    CHECK(report.find("ram")->detail.find("GB") != std::string::npos);
}
