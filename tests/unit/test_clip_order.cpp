#include <regex>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/ClipOrder.hpp"
#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

models::Clip clip(const std::string& id, const std::string& device, std::optional<std::string> at,
                  const std::string& file = "") {
    models::Clip c;
    c.id = id;
    c.device = device;
    c.recorded_at = std::move(at);
    c.source_path = "/footage/" + (file.empty() ? id + ".mp4" : file);
    return c;
}

std::vector<std::string> ids(const models::ClipList& list) {
    std::vector<std::string> out;
    for (const auto& c : list.clips) {
        out.push_back(c.id);
    }
    return out;
}

}  // namespace

TEST_CASE("device names from camera metadata", "[clock]") {
    CHECK(device_name("Apple", "iPhone 13", ".MOV") == "Apple iPhone 13");
    CHECK(device_name("GoPro", "GoPro HERO9", ".MP4") == "GoPro HERO9");  // make not repeated
    CHECK(device_name(std::nullopt, "DJI Mini", ".mp4") == "DJI Mini");
    CHECK(device_name("Sony", std::nullopt, ".mts") == "Sony");
    CHECK(device_name(std::nullopt, std::nullopt, ".mts") == "Kamera tanpa nama (.MTS)");
}

TEST_CASE("clip ids are stable, readable and safe", "[clock]") {
    const auto a = clip_id_for("/footage/hari 1/IMG_0001.MOV");
    CHECK(a == clip_id_for("/footage/hari 1/IMG_0001.MOV"));
    CHECK(a != clip_id_for("/footage/hari 2/IMG_0001.MOV"));
    CHECK(a.starts_with("img-0001-"));
    const std::regex safe("^[a-z0-9][a-z0-9-]*-[0-9a-f]{8}$");
    CHECK(std::regex_match(a, safe));
    CHECK(std::regex_match(clip_id_for("/footage/___.mp4"), safe));
    CHECK(clip_id_for("/footage/___.mp4").starts_with("klip-"));
    CHECK(clip_id_for("/x/Liburan Keluarga Panjang Sekali Namanya Ya.mp4").size() <= 24 + 9);
}

TEST_CASE("clips are ordered chronologically after clock offsets", "[clock]") {
    models::ClipList list;
    list.clips = {clip("gopro-1", "GoPro HERO9", "2026-07-01T03:00:30Z"),
                  clip("iphone-1", "Apple iPhone 13", "2026-07-01T02:00:00Z"),
                  clip("tanpa-waktu", "Kamera tanpa nama (.MTS)", std::nullopt),
                  clip("iphone-2", "Apple iPhone 13", "2026-07-01T02:01:00Z"),
                  clip("iphone-0", "Apple iPhone 13", "2026-07-01T02:00:00Z", "a.mp4")};
    apply_clock_offsets(list, {});
    CHECK(ids(list) == std::vector<std::string>{"iphone-0", "iphone-1", "iphone-2", "gopro-1", "tanpa-waktu"});
    CHECK(list.clips[0].recorded_at_corrected == "2026-07-01T02:00:00Z");
    CHECK_FALSE(list.clips[4].recorded_at_corrected.has_value());

    // The GoPro clock is one hour ahead: -1:00:00 puts its clip between the iPhone clips.
    apply_clock_offsets(list, {{"GoPro HERO9", -3600.0}});
    CHECK(ids(list) == std::vector<std::string>{"iphone-0", "iphone-1", "gopro-1", "iphone-2", "tanpa-waktu"});
    CHECK(list.clips[2].recorded_at_corrected == "2026-07-01T02:00:30Z");
    CHECK(list.clips[2].recorded_at == "2026-07-01T03:00:30Z");  // original kept
}

TEST_CASE("offset from a moment filmed by two cameras", "[clock]") {
    models::ClipList list;
    list.clips = {clip("iphone-1", "Apple iPhone 13", "2026-07-01T02:00:00Z"),
                  clip("gopro-1", "GoPro HERO9", "2026-07-01T03:00:20Z"),
                  clip("iphone-2", "Apple iPhone 13", "2026-07-01T02:05:00Z"),
                  clip("mts", "Kamera tanpa nama (.MTS)", std::nullopt)};
    // Splash at 30 s into iphone-1 is at 5 s into gopro-1.
    auto offset = offset_from_matching_moment(list, "iphone-1", 30.0, "gopro-1", 5.0, {});
    REQUIRE(offset.has_value());
    CHECK(*offset == Approx(-3595.0));
    // The reference camera's own correction is respected.
    auto shifted = offset_from_matching_moment(list, "iphone-1", 30.0, "gopro-1", 5.0, {{"Apple iPhone 13", 10.0}});
    CHECK(*shifted == Approx(-3585.0));

    CHECK(offset_from_matching_moment(list, "iphone-1", 0, "iphone-2", 0, {}).error().code ==
          ErrorCode::InvalidArgument);
    CHECK(offset_from_matching_moment(list, "iphone-1", 0, "mts", 0, {}).error().code == ErrorCode::InvalidArgument);
    CHECK_THAT(offset_from_matching_moment(list, "iphone-1", 0, "tidak-ada", 0, {}).error().message,
               ContainsSubstring("tidak-ada"));
}

TEST_CASE("clock offset text", "[clock]") {
    CHECK(parse_clock_offset("+3600") == Approx(3600.0));
    CHECK(parse_clock_offset("-90.5") == Approx(-90.5));
    CHECK(parse_clock_offset("1:00:00") == Approx(3600.0));
    CHECK(parse_clock_offset("-0:05") == Approx(-300.0));
    CHECK(parse_clock_offset("+1:02:03") == Approx(3723.0));
    CHECK_FALSE(parse_clock_offset(""));
    CHECK_FALSE(parse_clock_offset("+"));
    CHECK_FALSE(parse_clock_offset("1:75"));
    CHECK_FALSE(parse_clock_offset("satu jam"));
    CHECK_FALSE(parse_clock_offset("1:2:3:4"));
    CHECK_FALSE(parse_clock_offset("1::0"));
    CHECK(format_clock_offset(3723) == "+1:02:03");
    CHECK(format_clock_offset(-300) == "-0:05:00");
    CHECK(format_clock_offset(0) == "+0:00:00");
}

TEST_CASE("set_camera_offset updates project.json and re-sorts clips.json", "[clock]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data");
    REQUIRE(paths.ensure_layout().has_value());
    std::filesystem::create_directories(dir.path() / "footage");
    NewProjectOptions options;
    options.id = "trip";
    options.input_dirs = {dir.path() / "footage"};
    REQUIRE(create_project(paths, options).has_value());

    // Before ingest there is no clips.json; the offset is still stored.
    auto empty = set_camera_offset(paths, "trip", "GoPro HERO9", -3600.0);
    REQUIRE(empty.has_value());
    CHECK(empty->clips.empty());
    CHECK(load_project(paths, "trip")->camera_offsets_s.at("GoPro HERO9") == Approx(-3600.0));

    models::ClipList list;
    list.clips = {clip("gopro-1", "GoPro HERO9", "2026-07-01T03:00:30Z"),
                  clip("iphone-1", "Apple iPhone 13", "2026-07-01T02:00:45Z")};
    REQUIRE(save_document(paths.project_file("trip", "clips.json"), list).has_value());
    auto sorted = set_camera_offset(paths, "trip", "GoPro HERO9", -3600.4);
    REQUIRE(sorted.has_value());
    CHECK(ids(*sorted) == std::vector<std::string>{"gopro-1", "iphone-1"});
    auto saved = load_document<models::ClipList>(paths.project_file("trip", "clips.json"));
    CHECK(ids(*saved) == std::vector<std::string>{"gopro-1", "iphone-1"});
    CHECK(load_project(paths, "trip")->camera_offsets_s.at("GoPro HERO9") == Approx(-3600.0));  // rounded

    REQUIRE(set_camera_offset(paths, "trip", "GoPro HERO9", 0.0).has_value());
    CHECK(load_project(paths, "trip")->camera_offsets_s.empty());
    CHECK(set_camera_offset(paths, "tidak-ada", "x", 1.0).error().code == ErrorCode::NotFound);
}
