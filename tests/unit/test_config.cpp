#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Config.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("defaults load when the user has no config.yaml", "[config]") {
    test::TempDir dir;
    auto config = load_config(dir.path() / "config.yaml");
    REQUIRE(config.has_value());
    CHECK(config->schema_version == kConfigVersion);
    CHECK(config->tools.ffmpeg == "ffmpeg");
    CHECK(config->ollama.url == "http://127.0.0.1:11434");
    CHECK(config->whisper.language == "id");
    CHECK(config->llm.premium_provider == "manual");
    CHECK(config->llm.routing.at("story_plan") == "premium");
    CHECK(config->server.port == 8080);
    CHECK_FALSE(config->server.lan);
}

TEST_CASE("user values override defaults key by key", "[config]") {
    test::TempDir dir;
    const auto file = dir.path() / "config.yaml";
    test::write_file(file, R"(
schema_version: 1
ollama:
  url: "http://192.168.1.10:11434"
llm:
  fallback: "ollama:qwen2.5:7b"
  routing:
    vision_keyframe: "ollama:qwen2.5vl:3b"
)");
    auto config = load_config(file);
    REQUIRE(config.has_value());
    CHECK(config->ollama.url == "http://192.168.1.10:11434");
    CHECK(config->ollama.timeout_s == 300);  // untouched default
    CHECK(config->llm.routing.at("vision_keyframe") == "ollama:qwen2.5vl:3b");
    CHECK(config->llm.routing.at("clip_summary") == "ollama:qwen2.5:7b");  // merged, not replaced
    CHECK(config->ollama_models() == std::vector<std::string>{"qwen2.5:7b", "qwen2.5vl:3b"});
}

TEST_CASE("an empty config.yaml means defaults", "[config]") {
    test::TempDir dir;
    test::write_file(dir.path() / "config.yaml", "# kosong\n");
    CHECK(load_config(dir.path() / "config.yaml").has_value());
}

TEST_CASE("config mistakes are explained", "[config]") {
    test::TempDir dir;
    const auto file = dir.path() / "config.yaml";

    SECTION("typo in a key") {
        test::write_file(file, "olama:\n  url: http://x\n");
        auto r = load_config(file);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Validation);
        CHECK_THAT(r.error().message, ContainsSubstring("config.yaml"));
    }
    SECTION("wrong type") {
        test::write_file(file, "server:\n  port: delapan\n");
        auto r = load_config(file);
        REQUIRE_FALSE(r);
        CHECK_THAT(r.error().message, ContainsSubstring("/server/port"));
    }
    SECTION("unknown premium provider") {
        test::write_file(file, "llm:\n  premium_provider: anthropic_api\n");
        CHECK_FALSE(load_config(file).has_value());
    }
    SECTION("routing target that is not ollama or premium") {
        test::write_file(file, "llm:\n  routing:\n    clip_summary: gpt\n");
        CHECK_FALSE(load_config(file).has_value());
    }
    SECTION("broken YAML") {
        test::write_file(file, "ollama:\n\turl: x\n");
        auto r = load_config(file);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Parse);
        CHECK_THAT(r.error().message, ContainsSubstring("baris"));
    }
    SECTION("not a mapping") {
        test::write_file(file, "- satu\n- dua\n");
        auto r = load_config(file);
        REQUIRE_FALSE(r);
        CHECK_THAT(r.error().message, ContainsSubstring("kunci: nilai"));
    }
    SECTION("written by a newer TravelCut") {
        test::write_file(file, "schema_version: 7\n");
        auto r = load_config(file);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Unsupported);
    }
}

TEST_CASE("style defaults and overrides", "[config]") {
    test::TempDir dir;
    auto style = load_style(dir.path() / "style.yaml");
    REQUIRE(style.has_value());
    CHECK(style->thumbnail.max_words == 4);
    CHECK(style->subtitles.max_chars_per_line == 42);

    test::write_file(dir.path() / "style.yaml", "colors:\n  primary: \"#000000\"\nthumbnail:\n  max_words: 3\n");
    style = load_style(dir.path() / "style.yaml");
    REQUIRE(style.has_value());
    CHECK(style->colors.primary == "#000000");
    CHECK(style->colors.accent == "#FFC107");
    CHECK(style->thumbnail.max_words == 3);

    test::write_file(dir.path() / "style.yaml", "colors:\n  primary: biru\n");
    CHECK_FALSE(load_style(dir.path() / "style.yaml").has_value());
}

TEST_CASE("missing embedded default is an internal error", "[config]") {
    test::TempDir dir;
    auto r = load_settings_json(dir.path() / "x.yaml", "config", "config.yaml", 1, {});
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::Internal);
}
