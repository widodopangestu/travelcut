#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Embedded.hpp"
#include "core/Prompt.hpp"
#include "core/Schema.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("parse_prompt reads front matter and sections", "[prompt]") {
    const auto prompt = parse_prompt(
        "---\nname: contoh\nversion: 2\nschema: llm/contoh\n---\n\n# System\n\nKamu "
        "asisten.\n\n# User\n\nHalo {{nama}}.\n",
        "contoh.md");
    REQUIRE(prompt.has_value());
    CHECK(prompt->name == "contoh");
    CHECK(prompt->version == 2);
    CHECK(prompt->schema == "llm/contoh");
    CHECK(prompt->system == "Kamu asisten.");
    CHECK(prompt->user == "Halo {{nama}}.");
}

TEST_CASE("parse_prompt rejects broken prompts", "[prompt]") {
    CHECK_FALSE(parse_prompt("name: x\n# User\nhai", "a.md").has_value());            // no front matter
    CHECK_FALSE(parse_prompt("---\nname: x\n# User\nhai", "a.md").has_value());       // not closed
    CHECK_FALSE(parse_prompt("---\nname: x\n---\n# User\nhai", "a.md").has_value());  // no version
    CHECK_FALSE(parse_prompt("---\nname: x\nversion: nol\n---\n# User\nhai", "a.md").has_value());
    const auto empty_user = parse_prompt("---\nname: x\nversion: 1\n---\n# System\nhai\n", "a.md");
    REQUIRE_FALSE(empty_user.has_value());
    CHECK_THAT(empty_user.error().message, ContainsSubstring("# User"));
}

TEST_CASE("fill_template replaces placeholders and refuses missing values", "[prompt]") {
    auto filled = fill_template("Tema {{ tema }}, durasi {{durasi}} detik.", {{"tema", "pantai"}, {"durasi", "12"}});
    REQUIRE(filled.has_value());
    CHECK(*filled == "Tema pantai, durasi 12 detik.");
    auto missing = fill_template("Halo {{nama}}", {});
    REQUIRE_FALSE(missing.has_value());
    CHECK_THAT(missing.error().message, ContainsSubstring("{{nama}}"));
    CHECK_FALSE(fill_template("Halo {{nama", {{"nama", "x"}}).has_value());
}

TEST_CASE("every prompt in prompts/ parses and names a valid answer schema", "[prompt][schema]") {
    REQUIRE_FALSE(embedded::prompt_files().empty());
    for (const auto& file : embedded::prompt_files()) {
        INFO(file.path);
        const auto prompt = parse_prompt(file.text(), file.path);
        REQUIRE(prompt.has_value());
        CHECK(prompt->name + ".md" == std::string(file.path));
        if (prompt->name == "manual_package") {
            continue;  // wraps another prompt for paste mode; the answer schema is that prompt's
        }
        REQUIRE_FALSE(prompt->schema.empty());
        const auto schema_text = find_embedded(embedded::schema_files(), prompt->schema + ".schema.json");
        REQUIRE(schema_text.has_value());
        const auto schema = nlohmann::json::parse(*schema_text);
        CHECK(schema.at("additionalProperties") == false);
        // The schema itself must be usable by the validator.
        const auto violations = schema_violations(schema, nlohmann::json::object());
        for (const auto& v : violations) {
            CHECK_THAT(v.message, !ContainsSubstring("schema"));
        }
    }
}

TEST_CASE("describe_keyframe forbids invented location facts", "[prompt]") {
    const auto prompt = load_prompt("describe_keyframe");
    REQUIRE(prompt.has_value());
    CHECK_THAT(prompt->system, ContainsSubstring("Jangan menebak atau menyebut nama tempat"));
    CHECK_THAT(prompt->system, ContainsSubstring("harga"));
    CHECK_THAT(prompt->system, ContainsSubstring("jam buka"));
    CHECK_FALSE(load_prompt("tidak_ada").has_value());
}
