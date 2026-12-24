#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;

TEST_CASE("save and load a document", "[document]") {
    test::TempDir dir;
    const auto path = dir.path() / "work" / "p" / "worklog.json";
    models::WorkLog log;
    log.manual.push_back({"tinjau", 30, "2026-12-07", "", std::nullopt});
    REQUIRE(save_document(path, log).has_value());
    CHECK_FALSE(std::filesystem::exists(path.string() + ".tmp"));

    auto loaded = load_document<models::WorkLog>(path);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->manual.size() == 1);
    CHECK(loaded->manual[0].minutes == 30);
}

TEST_CASE("save refuses a document that breaks its schema", "[document]") {
    test::TempDir dir;
    models::Costs costs;
    costs.currency = "rupiah";  // must be a 3-letter code
    auto saved = save_document(dir.path() / "costs.json", costs);
    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error().code == ErrorCode::Validation);
    CHECK_THAT(saved.error().message, ContainsSubstring("costs.json"));
    CHECK_FALSE(std::filesystem::exists(dir.path() / "costs.json"));
}

TEST_CASE("loading problems give Indonesian errors", "[document]") {
    test::TempDir dir;
    const auto path = dir.path() / "jobs.json";

    SECTION("missing file") {
        auto r = load_document<models::JobList>(path);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::NotFound);
        CHECK_THAT(r.error().message, ContainsSubstring("tidak ditemukan"));
    }
    SECTION("broken JSON") {
        test::write_file(path, "{ not json");
        auto r = load_document<models::JobList>(path);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Parse);
        CHECK_THAT(r.error().message, ContainsSubstring("rusak"));
    }
    SECTION("no schema_version") {
        test::write_file(path, R"({"jobs": []})");
        auto r = load_document<models::JobList>(path);
        REQUIRE_FALSE(r);
        CHECK_THAT(r.error().message, ContainsSubstring("schema_version"));
    }
    SECTION("written by a newer TravelCut") {
        test::write_file(path, R"({"schema_version": 99, "jobs": []})");
        auto r = load_document<models::JobList>(path);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Unsupported);
        CHECK_THAT(r.error().message, ContainsSubstring("Perbarui TravelCut"));
    }
    SECTION("invalid content") {
        test::write_file(path, R"({"schema_version": 1, "jobs": [{"id": "x"}]})");
        auto r = load_document<models::JobList>(path);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Validation);
        CHECK_THAT(r.error().message, ContainsSubstring("/jobs/0"));
    }
}

TEST_CASE("old documents are migrated with a backup of the original", "[document][migration]") {
    test::TempDir dir;
    const auto path = dir.path() / "thing.json";
    test::write_file(path, R"({"schema_version": 1, "title": "lama"})");

    Migrator migrator;
    migrator.add_step("thing", 1, [](json& doc) -> Result<void> {
        doc["name"] = doc.at("title");
        doc.erase("title");
        return {};
    });
    migrator.add_step("thing", 2, [](json& doc) -> Result<void> {
        doc["tags"] = json::array();
        return {};
    });
    const DocumentContext ctx{nullptr, &migrator};

    auto loaded = load_json_document(path, "thing", 3, ctx);
    REQUIRE(loaded.has_value());
    CHECK((*loaded)["schema_version"] == 3);
    CHECK((*loaded)["name"] == "lama");
    CHECK((*loaded)["tags"].is_array());

    const auto backup = dir.path() / "thing.json.v1.bak";
    REQUIRE(std::filesystem::exists(backup));
    CHECK(json::parse(test::read_file(backup))["title"] == "lama");
    CHECK(json::parse(test::read_file(path))["schema_version"] == 3);

    SECTION("a second backup of the same version does not overwrite the first") {
        test::write_file(path, R"({"schema_version": 1, "title": "lagi"})");
        REQUIRE(load_json_document(path, "thing", 3, ctx).has_value());
        CHECK(std::filesystem::exists(dir.path() / "thing.json.v1.1.bak"));
        CHECK(json::parse(test::read_file(backup))["title"] == "lama");
    }
}

TEST_CASE("migration stops at a missing or failing step and leaves the file untouched", "[document][migration]") {
    test::TempDir dir;
    const auto path = dir.path() / "thing.json";
    const std::string original = R"({"schema_version": 1, "title": "lama"})";
    test::write_file(path, original);

    Migrator migrator;
    SECTION("missing step") {
        const DocumentContext ctx{nullptr, &migrator};
        auto r = load_json_document(path, "thing", 2, ctx);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Unsupported);
    }
    SECTION("failing step") {
        migrator.add_step("thing", 1, [](json&) -> Result<void> { return make_error(ErrorCode::Validation, "gagal"); });
        const DocumentContext ctx{nullptr, &migrator};
        auto r = load_json_document(path, "thing", 2, ctx);
        REQUIRE_FALSE(r);
        CHECK(r.error().message == "gagal");
    }
    CHECK(test::read_file(path) == original);
    CHECK_FALSE(std::filesystem::exists(dir.path() / "thing.json.v1.bak"));
}

TEST_CASE("builtin migrator has nothing to do for current documents", "[migration]") {
    json doc = {{"schema_version", 1}};
    auto r = Migrator::builtin().migrate("project", doc, 1);
    REQUIRE(r.has_value());
    CHECK(*r == 1);
}

TEST_CASE("text files are written atomically", "[document]") {
    test::TempDir dir;
    const auto path = dir.path() / "a" / "b.txt";
    REQUIRE(write_text_file_atomic(path, "halo").has_value());
    CHECK(test::read_file(path) == "halo");
    REQUIRE(write_text_file_atomic(path, "lagi").has_value());
    CHECK(*read_text_file(path) == "lagi");
}

TEST_CASE("writing into a folder that cannot be created fails cleanly", "[document]") {
    test::TempDir dir;
    test::write_file(dir.path() / "file", "x");
    auto r = write_text_file_atomic(dir.path() / "file" / "child.json", "{}");
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::Io);
}
