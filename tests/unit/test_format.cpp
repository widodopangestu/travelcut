#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Format.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("the built-in panduan_keluarga format follows the design", "[format]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    auto format = load_format(paths, "panduan_keluarga");
    REQUIRE(format.has_value());
    CHECK(format->target_duration_s == 720.0);
    CHECK(format->end_screen_s == 20.0);
    CHECK(format->min_segment_s == 1.5);
    REQUIRE(format->sections.size() == 7);
    CHECK(format->sections.front().id == "hook");
    CHECK(format->sections.back().id == "penutup");
    CHECK_FALSE(format->section("spot")->optional);
    CHECK(format->section("kuliner")->optional);
    CHECK(format->section("tidak-ada") == nullptr);
}

TEST_CASE("a user format overrides the default and is validated", "[format]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    const auto file = dir.path() / "data" / "formats" / "pendek.yaml";
    test::write_file(file,
                     "schema_version: 1\nid: pendek\nname: Pendek\naspect: \"16:9\"\ntarget_duration_s: 90\n"
                     "sections:\n  - {id: isi, title: Isi, share: 0.7}\n  - {id: akhir, title: Akhir, share: 0.3}\n"
                     "music_moods: [santai]\n");
    auto format = load_format(paths, "pendek");
    REQUIRE(format.has_value());
    CHECK(format->target_duration_s == 90.0);
    CHECK(format->min_segment_s == 1.5);  // default

    test::write_file(file,
                     "schema_version: 1\nid: pendek\nname: Pendek\naspect: \"16:9\"\ntarget_duration_s: 90\n"
                     "sections:\n  - {id: isi, title: Isi, share: 0.5}\nmusic_moods: [santai]\n");
    auto bad_shares = load_format(paths, "pendek");
    REQUIRE_FALSE(bad_shares.has_value());
    CHECK_THAT(bad_shares.error().message, ContainsSubstring("harus 1"));

    test::write_file(file, "schema_version: 1\nid: pendek\nname: Pendek\n");
    CHECK_FALSE(load_format(paths, "pendek").has_value());

    auto unknown = load_format(paths, "tidak_ada");
    REQUIRE_FALSE(unknown.has_value());
    CHECK_THAT(unknown.error().message, ContainsSubstring("tidak dikenal"));
}

TEST_CASE("the effective target is limited by usable footage", "[format]") {
    VideoFormat f;
    f.target_duration_s = 720.0;
    f.min_duration_s = 60.0;
    f.max_footage_use = 0.6;
    CHECK(effective_target_s(f, 3600.0) == 720.0);  // plenty of footage
    CHECK(effective_target_s(f, 300.0) == 180.0);   // short trip
    CHECK(effective_target_s(f, 40.0) == 60.0);     // never below the minimum
}
