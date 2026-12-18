#include <array>
#include <map>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Paths.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

EnvLookup env_of(std::map<std::string, std::string> values) {
    return [values = std::move(values)](std::string_view name) -> std::optional<std::string> {
        if (auto it = values.find(std::string(name)); it != values.end()) {
            return it->second;
        }
        return std::nullopt;
    };
}

}  // namespace

TEST_CASE("default data folder per OS", "[paths]") {
    CHECK(*default_data_dir(Platform::Linux, env_of({{"HOME", "/home/a"}})) ==
          fs::path("/home/a/.local/share/travelcut"));
    CHECK(*default_data_dir(Platform::Linux, env_of({{"HOME", "/home/a"}, {"XDG_DATA_HOME", "/data"}})) ==
          fs::path("/data/travelcut"));
    CHECK(*default_data_dir(Platform::Windows, env_of({{"APPDATA", "C:/Users/a/AppData/Roaming"}})) ==
          fs::path("C:/Users/a/AppData/Roaming") / "TravelCut");
    CHECK(*default_data_dir(Platform::MacOS, env_of({{"HOME", "/Users/a"}})) ==
          fs::path("/Users/a/Library/Application Support/TravelCut"));
}

TEST_CASE("missing environment gives an actionable error", "[paths]") {
    for (const auto platform : {Platform::Linux, Platform::MacOS, Platform::Windows}) {
        auto r = default_data_dir(platform, env_of({}));
        REQUIRE_FALSE(r);
        CHECK_THAT(r.error().message, ContainsSubstring("--data-dir"));
    }
}

TEST_CASE("data folder resolution order", "[paths]") {
    const auto env = env_of({{"HOME", "/home/a"}, {"TRAVELCUT_DATA_DIR", "/env/data"}});
    CHECK(*resolve_data_dir(fs::path("/cli/data"), Platform::Linux, env) == fs::absolute("/cli/data"));
    CHECK(*resolve_data_dir(std::nullopt, Platform::Linux, env) == fs::absolute("/env/data"));
    CHECK(*resolve_data_dir(fs::path(), Platform::Linux, env_of({{"HOME", "/h"}})) ==
          fs::path("/h/.local/share/travelcut"));
    CHECK(resolve_data_dir(fs::path("relatif"), Platform::Linux, env)->is_absolute());
}

TEST_CASE("system environment lookup", "[paths]") {
    const auto env = system_env();
    CHECK_FALSE(env("TRAVELCUT_SURELY_UNSET_VARIABLE_123").has_value());
    CHECK((current_platform() == Platform::Linux || current_platform() == Platform::Windows ||
           current_platform() == Platform::MacOS));
}

TEST_CASE("project ids are safe folder names", "[paths]") {
    CHECK(validate_project_id("pantai-sawarna-2026").has_value());
    CHECK(validate_project_id("trip_1").has_value());
    for (const char* bad : {"", "../rumah", "Pantai", "a/b", "-awal", "_awal", "spasi di tengah", "titik.json"}) {
        INFO(bad);
        CHECK_FALSE(validate_project_id(bad).has_value());
    }
    CHECK_FALSE(validate_project_id(std::string(65, 'a')).has_value());
    CHECK_THAT(validate_project_id("X").error().message, ContainsSubstring("contoh"));
}

TEST_CASE("layout of the data folder", "[paths]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data-root");
    REQUIRE(paths.ensure_layout().has_value());
    for (const auto& sub : {"data", "models", "music", "brand", "logs", "work"}) {
        CHECK(fs::is_directory(paths.root() / sub));
    }
    CHECK(paths.config_file() == paths.root() / "config.yaml");
    CHECK(paths.style_file() == paths.root() / "style.yaml");
    CHECK(paths.glossary_file() == paths.root() / "data" / "glossary.yaml");
    CHECK(paths.project_logs_dir("p1") == paths.root() / "work" / "p1" / "logs");
    CHECK(paths.project_file("p1", "clips.json") == paths.root() / "work" / "p1" / "clips.json");
}

TEST_CASE("layout fails cleanly when the root is a file", "[paths]") {
    test::TempDir dir;
    test::write_file(dir.path() / "file", "x");
    const Paths paths(dir.path() / "file");
    auto r = paths.ensure_layout();
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::Io);
}

TEST_CASE("defaults are copied once and never overwrite user changes", "[paths]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    REQUIRE(paths.ensure_layout().has_value());

    auto copied = paths.install_defaults(embedded::defaults_files());
    REQUIRE(copied.has_value());
    CHECK_FALSE(copied->empty());
    CHECK(fs::exists(paths.config_file()));
    CHECK(fs::exists(paths.style_file()));

    test::write_file(paths.config_file(), "# punya saya\n");
    auto again = paths.install_defaults(embedded::defaults_files());
    REQUIRE(again.has_value());
    CHECK(again->empty());
    CHECK(test::read_file(paths.config_file()) == "# punya saya\n");

    fs::remove(paths.style_file());
    again = paths.install_defaults(embedded::defaults_files());
    REQUIRE(again.has_value());
    CHECK(*again == std::vector<fs::path>{"style.yaml"});
}

TEST_CASE("embedded defaults with unsafe paths are rejected", "[paths]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "root");
    static const unsigned char data[] = {'x'};
    for (const char* bad : {"../escape.txt", "/abs.txt", "a/../../b.txt"}) {
        const std::array files = {EmbeddedFile{bad, std::span<const unsigned char>(data, 1)}};
        auto r = paths.install_defaults(files);
        INFO(bad);
        CHECK_FALSE(r.has_value());
    }
    CHECK_FALSE(fs::exists(dir.path() / "escape.txt"));
}

TEST_CASE("embedded lookup", "[paths]") {
    CHECK(find_embedded(embedded::defaults_files(), "config.yaml").has_value());
    CHECK_FALSE(find_embedded(embedded::defaults_files(), "nope.yaml").has_value());
}
