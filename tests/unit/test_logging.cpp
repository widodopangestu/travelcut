#include <spdlog/spdlog.h>
#include <catch2/catch_test_macros.hpp>

#include "core/Logging.hpp"
#include "core/TimeUtil.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

TEST_CASE("project logs go to work/<project>/logs", "[logging]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    init_logging(false, paths.logs_dir() / "travelcut.log");
    spdlog::info("pesan global");

    auto log = project_logger(paths, "log-test");
    log->info("pesan proyek");
    log->flush();
    spdlog::default_logger()->flush();
    CHECK(project_logger(paths, "log-test") == log);  // reused

    CHECK(test::read_file(paths.project_logs_dir("log-test") / "travelcut.log").find("pesan proyek") !=
          std::string::npos);
    CHECK(test::read_file(paths.logs_dir() / "travelcut.log").find("pesan global") != std::string::npos);
    spdlog::drop("project:log-test");
}

TEST_CASE("timestamps are ISO-8601 UTC", "[logging]") {
    const auto tp = std::chrono::sys_days{std::chrono::year{2026} / 12 / 18} + std::chrono::hours{5} +
                    std::chrono::minutes{0} + std::chrono::seconds{40};
    CHECK(iso8601_utc(tp) == "2026-12-18T05:00:40Z");
    CHECK(now_iso8601_utc().size() == 20);
    CHECK(today_utc().size() == 10);
}

// Regression (Fase 7B): the server keeps loggers open for hours; lines stayed in spdlog's
// buffer, so the Pipeline page showed an empty log while a job was running.
TEST_CASE("log lines reach the file without an explicit flush", "[logging]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    init_logging(false, paths.logs_dir() / "travelcut.log");
    auto log = project_logger(paths, "log-langsung");
    log->debug("menjalankan: ffmpeg");
    log->info("Tahap ingest dimulai.");
    spdlog::warn("peringatan global");
    CHECK(test::read_file(paths.project_logs_dir("log-langsung") / "travelcut.log").find("Tahap ingest dimulai.") !=
          std::string::npos);
    CHECK(test::read_file(paths.project_logs_dir("log-langsung") / "travelcut.log").find("menjalankan: ffmpeg") !=
          std::string::npos);
    CHECK(test::read_file(paths.logs_dir() / "travelcut.log").find("peringatan global") != std::string::npos);
    spdlog::drop("project:log-langsung");
}
