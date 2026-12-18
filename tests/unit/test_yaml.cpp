#include <catch2/catch_test_macros.hpp>

#include "core/Yaml.hpp"

using namespace tc;
using nlohmann::json;

TEST_CASE("YAML scalars become typed JSON", "[yaml]") {
    auto j = yaml_to_json(R"(
port: 8080
ratio: 1.5
negative: -3
on: true
off: false
nothing: ~
empty:
quoted_number: "007"
single_quoted: 'true'
text: halo dunia
version_like: 1.2.3
list: [1, dua, 3.5]
nested:
  a: {b: 1}
)",
                          "test.yaml");
    REQUIRE(j.has_value());
    CHECK((*j)["port"] == 8080);
    CHECK((*j)["port"].is_number_integer());
    CHECK((*j)["ratio"] == 1.5);
    CHECK((*j)["negative"] == -3);
    CHECK((*j)["on"] == true);
    CHECK((*j)["off"] == false);
    CHECK((*j)["nothing"].is_null());
    CHECK((*j)["empty"].is_null());
    CHECK((*j)["quoted_number"] == "007");
    CHECK((*j)["single_quoted"] == "true");
    CHECK((*j)["text"] == "halo dunia");
    CHECK((*j)["version_like"] == "1.2.3");
    CHECK((*j)["list"] == json::array({1, "dua", 3.5}));
    CHECK((*j)["nested"]["a"]["b"] == 1);
}

TEST_CASE("empty YAML is an empty object", "[yaml]") {
    auto j = yaml_to_json("", "x.yaml");
    REQUIRE(j.has_value());
    CHECK(*j == json::object());
}

TEST_CASE("YAML syntax errors report the line", "[yaml]") {
    auto j = yaml_to_json("a: 1\nb: [1, 2\n", "rusak.yaml");
    REQUIRE_FALSE(j);
    CHECK(j.error().code == ErrorCode::Parse);
    CHECK(j.error().message.find("rusak.yaml") != std::string::npos);
}

TEST_CASE("deep merge merges objects and replaces everything else", "[yaml]") {
    json base = {{"a", {{"x", 1}, {"y", 2}}}, {"list", {1, 2}}, {"keep", true}};
    const json overlay = {{"a", {{"y", 3}, {"z", 4}}}, {"list", {9}}, {"new", "n"}};
    deep_merge(base, overlay);
    CHECK(base == json{{"a", {{"x", 1}, {"y", 3}, {"z", 4}}}, {"list", {9}}, {"keep", true}, {"new", "n"}});

    json scalar = 1;
    deep_merge(scalar, json{{"a", 1}});
    CHECK(scalar == json{{"a", 1}});
}
