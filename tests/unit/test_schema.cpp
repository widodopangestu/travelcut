#include <array>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Schema.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;

namespace {

const unsigned char kBroken[] = {'{', 'x'};
const unsigned char kSimple[] = R"({"type": "object", "required": ["a"]})";

}  // namespace

TEST_CASE("every builtin schema compiles", "[schema]") {
    for (const auto& file : embedded::schema_files()) {
        const std::string name(file.path);
        INFO(name);
        CHECK(json::parse(file.text())["$schema"] == "http://json-schema.org/draft-07/schema#");
        if (name == "common.schema.json") {
            continue;
        }
        const std::string kind = name.substr(0, name.size() - std::string(".schema.json").size());
        CHECK(SchemaRegistry::builtin().has(kind));
        auto result = SchemaRegistry::builtin().violations(kind, json::object());
        REQUIRE(result.has_value());   // compiles and validates
        CHECK_FALSE(result->empty());  // an empty object is never a valid document
    }
}

TEST_CASE("unknown or broken schemas are reported", "[schema]") {
    const std::array files = {
        EmbeddedFile{"broken.schema.json", std::span<const unsigned char>(kBroken, sizeof(kBroken))},
        EmbeddedFile{"simple.schema.json", std::span<const unsigned char>(kSimple, sizeof(kSimple) - 1)},
    };
    const SchemaRegistry registry(files);

    CHECK_FALSE(registry.has("missing"));
    auto missing = registry.violations("missing", json::object());
    REQUIRE_FALSE(missing);
    CHECK(missing.error().code == ErrorCode::Internal);

    auto broken = registry.violations("broken", json::object());
    REQUIRE_FALSE(broken);
    CHECK_THAT(broken.error().message, ContainsSubstring("rusak"));

    CHECK(registry.validate("simple", json{{"a", 1}}, "x.json").has_value());
    auto invalid = registry.validate("simple", json::object(), "x.json");
    REQUIRE_FALSE(invalid);
    CHECK_THAT(invalid.error().message, ContainsSubstring("x.json"));
    CHECK_THAT(invalid.error().message, ContainsSubstring("utama"));
}

TEST_CASE("validation detail lists at most five problems", "[schema]") {
    json clips = {{"schema_version", 1}, {"clips", json::array()}};
    for (int i = 0; i < 8; ++i) {
        clips["clips"].push_back(json{{"id", "c"}});
    }
    auto r = SchemaRegistry::builtin().validate("clips", clips, "clips.json");
    REQUIRE_FALSE(r);
    CHECK_THAT(r.error().detail, ContainsSubstring("masalah lain"));
}
