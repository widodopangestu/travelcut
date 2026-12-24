#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "core/Brand.hpp"
#include "core/ColorMatch.hpp"
#include "core/Narration.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace fs = std::filesystem;

namespace {

models::Clip clip(const std::string& id, double duration, std::string device = "HP") {
    models::Clip c;
    c.id = id;
    c.duration_s = duration;
    c.width = 1920;
    c.height = 1080;
    c.device = std::move(device);
    return c;
}

models::Segment seg(const std::string& id, const std::string& clip_id, double start, double end) {
    models::Segment s;
    s.id = id;
    s.clip_id = clip_id;
    s.start_s = start;
    s.end_s = end;
    return s;
}

models::EditPlan three_sections() {
    models::EditPlan plan;
    plan.sections = {
        {"hook", "Hook", "", "santai", {seg("s1", "a", 0.0, 8.0)}},
        {"perjalanan", "Perjalanan", "", "santai", {seg("s2", "a", 10.0, 20.0), seg("s3", "b", 0.0, 10.0)}},
        {"penutup", "Penutup", "", "santai", {seg("s4", "c", 0.0, 25.0)}},
    };
    return plan;
}

models::NarrationTake take(const std::string& id, models::NarrationSlot slot, double duration) {
    models::NarrationTake t;
    t.id = id;
    t.slot = slot;
    t.label = "pembuka";
    t.duration_s = duration;
    return t;
}

// A flat picture with a little texture so the spread is not zero.
cv::Mat picture(int r, int g, int b, int spread) {
    cv::Mat img(90, 160, CV_8UC3);
    for (int y = 0; y < img.rows; ++y) {
        for (int x = 0; x < img.cols; ++x) {
            const int d = ((x + y) % 2 == 0) ? spread : -spread;
            img.at<cv::Vec3b>(y, x) =
                cv::Vec3b(static_cast<uchar>(b + d), static_cast<uchar>(g + d), static_cast<uchar>(r + d));
        }
    }
    return img;
}

}  // namespace

TEST_CASE("narration takes get ids, labels and default places", "[narration]") {
    models::NarrationList list;
    CHECK(next_take_id(list, models::NarrationSlot::Intro) == "intro-1");
    list.takes.push_back(take("intro-1", models::NarrationSlot::Intro, 5.0));
    list.takes.push_back(take("intro-3", models::NarrationSlot::Intro, 5.0));
    CHECK(next_take_id(list, models::NarrationSlot::Intro) == "intro-4");
    CHECK(next_take_id(list, models::NarrationSlot::CostRecap) == "rekap_biaya-1");
    CHECK(find_take(list, "intro-3") != nullptr);
    CHECK(find_take(list, "penutup-1") == nullptr);
    CHECK(narration_slot_label(models::NarrationSlot::CostRecap) == "Rekap biaya");
    CHECK(narration_slot_label(models::NarrationSlot::Closing) == "Penutup");

    const auto plan = three_sections();
    CHECK(default_place(plan, models::NarrationSlot::Intro, std::nullopt).section_id == "perjalanan");
    CHECK(default_place(plan, models::NarrationSlot::CostRecap, std::string("perjalanan")).section_id == "perjalanan");
    CHECK(default_place(plan, models::NarrationSlot::CostRecap, std::string("kuliner")).section_id == "penutup");
    const auto closing = default_place(plan, models::NarrationSlot::Closing, std::nullopt);
    CHECK(closing.section_id == "penutup");
    CHECK(closing.position == 0);
}

TEST_CASE("narration picture avoids speech and footage already in the plan", "[narration]") {
    models::ClipList clips;
    clips.clips = {clip("a", 30.0), clip("b", 12.0), clip("short", 3.0)};
    clips.clips.push_back(clip("none", 30.0));
    clips.clips.back().width = 0;  // unreadable picture
    models::Transcript transcript;
    models::TranscriptSegment talk;
    talk.start_s = 0.0;
    talk.end_s = 12.0;
    talk.text = "halo semuanya";
    transcript.clips.push_back(models::ClipTranscript{"b", {talk}});
    const auto plan = three_sections();

    const auto pick = pick_broll(clips, &transcript, plan, "perjalanan", 6.0);
    REQUIRE(pick.has_value());
    CHECK(pick->clip_id == "a");
    CHECK(pick->end_s - pick->start_s == Approx(6.0));
    // Clip a seconds 0-8 and 10-20 are already in the plan: the quiet stretch after 20 wins.
    CHECK(pick->start_s >= 20.0 - 1e-9);
    CHECK(pick->speech_s == Approx(0.0));
    CHECK_FALSE(pick_broll(clips, &transcript, plan, "perjalanan", 40.0).has_value());
}

TEST_CASE("narration segments are placed, moved and removed", "[narration]") {
    auto plan = three_sections();
    const auto t = take("intro-1", models::NarrationSlot::Intro, 6.0);
    const BrollPick picture{"a", 22.0, 28.0, 0.0};
    REQUIRE(place_narration(plan, t, {"perjalanan", 1}, picture));
    const auto& placed = plan.sections[1].segments[1];
    CHECK(placed.id == "narasi-intro-1");
    CHECK(placed.kind == models::SegmentKind::Narration);
    CHECK(placed.narration_id == "intro-1");
    CHECK_THAT(placed.reason, ContainsSubstring("Narasi Intro"));
    CHECK(narration_place(plan, "intro-1")->position == 1);

    // Placing again moves it instead of adding a second one.
    REQUIRE(place_narration(plan, t, {"penutup", 0}, picture));
    CHECK(plan.sections[1].segments.size() == 2);
    CHECK(narration_place(plan, "intro-1")->section_id == "penutup");

    CHECK(place_narration(plan, t, {"tidak-ada", 0}, picture).error().code == ErrorCode::NotFound);
    CHECK(place_narration(plan, t, {"hook", 5}, picture).error().code == ErrorCode::InvalidArgument);
    // A failed move leaves the narration where it was.
    CHECK(narration_place(plan, "intro-1")->section_id == "penutup");
    CHECK(remove_narration(plan, "intro-1"));
    CHECK_FALSE(remove_narration(plan, "intro-1"));
    CHECK_FALSE(narration_place(plan, "intro-1").has_value());
}

TEST_CASE("colour matching brings two cameras to one reference on test images", "[color]") {
    const auto warm = image_color_stats(picture(200, 140, 90, 20));
    const auto cool = image_color_stats(picture(150, 150, 170, 30));
    CHECK(warm.mean[0] == Approx(200.0).margin(0.5));
    CHECK(warm.mean[2] == Approx(90.0).margin(0.5));
    CHECK(warm.stddev[0] == Approx(20.0).margin(0.5));

    models::DeviceColor fix;
    color_correction(cool, warm, fix);
    // Spread 30 -> 20 is a gain of 0.667, clamped to the lower limit.
    CHECK(fix.gain[0] == Approx(kMinColorGain));
    const cv::Mat corrected = apply_color_fix(picture(150, 150, 170, 30), fix);
    const auto after = image_color_stats(corrected);
    for (std::size_t c = 0; c < 3; ++c) {
        CHECK(std::abs(after.mean[c] - warm.mean[c]) < 1.5);
        CHECK(std::abs(after.mean[c] - warm.mean[c]) < std::abs(cool.mean[c] - warm.mean[c]) + 1e-9);
    }
    const auto filter = color_fix_filter(fix);
    CHECK_THAT(filter, ContainsSubstring("lutrgb=r='clip(val*0.7500"));
    CHECK(color_fix_filter(models::DeviceColor{}).empty());

    // Mostly black frames still give stats (all pixels are used).
    const auto dark = image_color_stats(picture(4, 4, 4, 2));
    CHECK(dark.pixels > 0.0);
    const auto pooled = pool_color_stats({warm, cool});
    CHECK(pooled.mean[0] == Approx(175.0).margin(0.5));
}

TEST_CASE("colour match picks the reference camera and keeps the user's choice", "[color]") {
    const test::TempDir dir;
    cv::Mat a = picture(200, 140, 90, 20);
    cv::Mat b = picture(150, 150, 170, 30);
    REQUIRE(cv::imwrite((dir.path() / "a.jpg").string(), a));
    REQUIRE(cv::imwrite((dir.path() / "b.jpg").string(), b));
    std::vector<DeviceFrames> devices = {{"GoPro", 2, 40.0, {dir.path() / "a.jpg"}},
                                         {"HP", 5, 300.0, {dir.path() / "b.jpg", dir.path() / "hilang.jpg"}}};
    auto match = measure_color_match(devices, std::nullopt);
    CHECK(match.reference_device == "HP");
    CHECK_FALSE(match.reference_chosen);
    CHECK(color_match_active(match));
    REQUIRE(device_color(match, "HP") != nullptr);
    CHECK(color_fix_filter(*device_color(match, "HP")).empty());
    CHECK_FALSE(color_fix_filter(*device_color(match, "GoPro")).empty());

    auto chosen = match;
    chosen.reference_device = "GoPro";
    chosen.reference_chosen = true;
    chosen.enabled = false;
    const auto again = measure_color_match(devices, chosen);
    CHECK(again.reference_device == "GoPro");
    CHECK_FALSE(again.enabled);
    CHECK_FALSE(color_match_active(again));

    devices.pop_back();
    const auto single = measure_color_match(devices, std::nullopt);
    CHECK_FALSE(color_match_active(single));
}

TEST_CASE("brand fonts without a free licence are refused", "[brand]") {
    const test::TempDir dir;
    const auto fonts = dir.path() / "fonts";
    test::write_file(fonts / "Nunito" / "Nunito-Bold.ttf", "font");
    test::write_file(fonts / "Nunito" / "OFL.txt",
                     "Copyright 2014 The Nunito Project Authors\n"
                     "This Font Software is licensed under the SIL Open Font License, "
                     "Version 1.1.");
    test::write_file(fonts / "Toko-Regular.otf", "font");  // no licence at all
    test::write_file(fonts / "Mahal" / "Mahal.ttf", "font");
    test::write_file(fonts / "Mahal" / "license.txt", "Desktop license, all rights reserved.");
    test::write_file(dir.path() / "logo.png", "png");
    test::write_file(dir.path() / "intro.mov", "mov");

    const auto brand = scan_brand(dir.path());
    REQUIRE(brand.fonts.size() == 3);
    CHECK(brand.logo.has_value());
    CHECK(brand.intro.has_value());
    CHECK_FALSE(brand.outro.has_value());

    const auto* nunito = find_font(brand, "Nunito-Bold.ttf");
    REQUIRE(nunito != nullptr);
    CHECK(nunito->usable());
    CHECK_THAT(nunito->license, ContainsSubstring("Open Font License"));
    CHECK_THAT(find_font(brand, "Toko-Regular.otf")->problem, ContainsSubstring("tidak punya file lisensi"));
    CHECK_THAT(find_font(brand, "Mahal/Mahal.ttf")->problem, ContainsSubstring("tidak dikenali"));

    const auto ok = resolve_font(brand, "Nunito/Nunito-Bold.ttf", "judul");
    CHECK(ok.warning.empty());
    CHECK(ok.path == nunito->path.string());
    const auto refused = resolve_font(brand, "Toko-Regular.otf", "judul");
    CHECK(refused.path.empty());
    CHECK_THAT(refused.warning, ContainsSubstring("Dipakai font bawaan"));
    CHECK_THAT(resolve_font(brand, "Hilang.ttf", "teks").warning, ContainsSubstring("tidak ada di folder brand/fonts"));
    CHECK(resolve_font(brand, "", "teks").path.empty());

    CHECK(check_style_font(brand, "Nunito-Bold.ttf", "judul"));
    CHECK(check_style_font(brand, "Mahal/Mahal.ttf", "judul").error().code == ErrorCode::Validation);
    CHECK(check_style_font(brand, "Hilang.ttf", "judul").error().code == ErrorCode::Validation);
    CHECK(check_style_font(brand, "", "judul"));

    CHECK(recognize_font_license("Licensed under the Apache License, Version 2.0").find("Apache") != std::string::npos);
    CHECK(recognize_font_license("All rights reserved").empty());
    CHECK(valid_font_file_name("Nunito-Bold.ttf"));
    CHECK_FALSE(valid_font_file_name("../x.ttf"));
    CHECK_FALSE(valid_font_file_name("font.exe"));
}
