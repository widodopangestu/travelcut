#include <algorithm>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Diagnose.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

bool has_entry(const DiagnoseSummary& s, const std::string& name) {
    return std::ranges::find(s.entries, name) != s.entries.end();
}

}  // namespace

TEST_CASE("diagnostic bundle contains logs and settings but no private data", "[diagnose]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data");
    REQUIRE(paths.ensure_layout().has_value());
    REQUIRE(paths.install_defaults(embedded::defaults_files()).has_value());
    test::write_file(paths.glossary_file(), "family:\n  - name: Sari\n    role: Kakak\n");
    test::write_file(paths.logs_dir() / "travelcut.log", "memproses " + paths.root().string() + " untuk Sari\n");
    test::write_file(paths.project_logs_dir("p1") / "travelcut.log", "ingest selesai\n");
    test::write_file(paths.project_file("p1", "worklog.json"), R"({"schema_version":1})");
    test::write_file(paths.project_file("p1", "transcript.json"), "rahasia");
    test::write_file(paths.project_file("p1", "brief.json"), "rahasia");
    test::write_file(paths.models_dir() / "ggml.bin", "model");
    test::write_file(paths.logs_dir() / "huge.log", std::string(11U * 1024U * 1024U, 'x'));

    DoctorReport report;
    report.checks.push_back({"ffmpeg", "FFmpeg", CheckLevel::Ok, "versi 6", ""});
    const auto rules = RedactionRules::for_paths(paths, dir.path());
    auto summary = create_diagnostic_bundle(paths, std::string("p1"), report, rules, dir.path() / "diag.zip");
    REQUIRE(summary.has_value());

    for (const char* expected : {"MANIFEST.txt", "versions.json", "settings/config.yaml", "settings/style.yaml",
                                 "logs/travelcut.log", "project/p1/logs/travelcut.log", "project/p1/worklog.json"}) {
        INFO(expected);
        CHECK(has_entry(*summary, expected));
    }
    CHECK(has_entry(*summary, "logs/huge.log (dilewati: lebih dari 10 MB)"));

    const std::string zip = test::read_file(dir.path() / "diag.zip");
    CHECK(zip.find("rahasia") == std::string::npos);
    CHECK(zip.find("model") != std::string::npos);  // only as part of normal words, never the file
    CHECK(zip.find("ggml.bin") == std::string::npos);
    CHECK(zip.find("Sari") == std::string::npos);
    CHECK(zip.find("<Kakak>") != std::string::npos);
    CHECK(zip.find("<DATA>") != std::string::npos);
    CHECK(zip.find("\"ffmpeg\"") != std::string::npos);
}

TEST_CASE("diagnostic bundle without a project", "[diagnose]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    REQUIRE(paths.ensure_layout().has_value());
    auto summary =
        create_diagnostic_bundle(paths, std::nullopt, DoctorReport{}, RedactionRules{}, dir.path() / "d.zip");
    REQUIRE(summary.has_value());
    CHECK(summary->entries.size() == 2);  // manifest + versions; no settings copied yet
}

TEST_CASE("diagnostic bundle rejects unknown or unsafe projects", "[diagnose]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    REQUIRE(paths.ensure_layout().has_value());
    auto r = create_diagnostic_bundle(paths, std::string("tidak-ada"), DoctorReport{}, RedactionRules{},
                                      dir.path() / "d.zip");
    REQUIRE_FALSE(r);
    CHECK_THAT(r.error().message, ContainsSubstring("tidak ditemukan"));
    r = create_diagnostic_bundle(paths, std::string("../luar"), DoctorReport{}, RedactionRules{}, dir.path() / "d.zip");
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("the server token is removed from the diagnostic bundle", "[diagnose]") {
    tc::test::TempDir dir;
    const tc::Paths paths(dir.path());
    const std::string token(64, 'f');
    tc::test::write_file(paths.server_dir() / "token", token + "\n");
    const auto rules = tc::RedactionRules::for_paths(paths, {});
    CHECK(tc::redact("GET /?token=" + token, rules) == "GET /?token=<TOKEN>");
}
