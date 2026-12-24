#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/ProjectStore.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

TEST_CASE("path containment", "[project]") {
    CHECK(path_is_within("/a/b/c", "/a/b"));
    CHECK(path_is_within("/a/b", "/a/b"));
    CHECK(path_is_within("/a/b/", "/a/b"));
    CHECK(path_is_within("/a/b", "/a/b/"));
    CHECK_FALSE(path_is_within("/a/bc", "/a/b"));
    CHECK_FALSE(path_is_within("/a", "/a/b"));
    CHECK(path_is_within("/a/x/../b/c", "/a/b"));
}

TEST_CASE("creating and loading projects", "[project]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data");
    REQUIRE(paths.ensure_layout().has_value());
    fs::create_directories(dir.path() / "footage" / "hari1");
    fs::create_directories(dir.path() / "footage2");

    NewProjectOptions options;
    options.id = "pantai-2026-07";
    options.name = "Pantai Juli";
    options.input_dirs = {dir.path() / "footage" / "hari1" / "..", dir.path() / "footage2"};
    options.theme = models::Theme::Beach;
    auto created = create_project(paths, options);
    REQUIRE(created.has_value());
    CHECK(created->input_dirs[0] == (dir.path() / "footage").lexically_normal().string());
    CHECK(created->status == models::ProjectStatus::Planned);
    CHECK_FALSE(created->created_at.empty());

    auto loaded = load_project(paths, "pantai-2026-07");
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == "Pantai Juli");
    CHECK(loaded->theme == models::Theme::Beach);

    auto again = create_project(paths, options);
    REQUIRE_FALSE(again);
    CHECK_THAT(again.error().message, ContainsSubstring("sudah ada"));

    auto missing = load_project(paths, "belum-ada");
    REQUIRE_FALSE(missing);
    CHECK_THAT(missing.error().message, ContainsSubstring("travelcut new belum-ada"));
    CHECK_FALSE(load_project(paths, "../keluar").has_value());
}

TEST_CASE("project creation refuses bad input folders", "[project]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "footage" / "travelcut-data");
    REQUIRE(paths.ensure_layout().has_value());
    NewProjectOptions options;
    options.id = "trip";
    CHECK_THAT(create_project(paths, options).error().message, ContainsSubstring("--input"));
    options.input_dirs = {dir.path() / "tidak-ada"};
    CHECK_THAT(create_project(paths, options).error().message, ContainsSubstring("tidak ditemukan"));
    options.input_dirs = {dir.path() / "footage"};  // contains <DATA>
    CHECK_THAT(create_project(paths, options).error().message, ContainsSubstring("--data-dir"));
    options.id = "Bukan Slug";
    CHECK_FALSE(create_project(paths, options).has_value());
}
