#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/TimeUtil.hpp"
#include "services/FFmpeg.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

MediaInfo parse_fixture(const std::string& name) {
    const auto text = test::read_file(std::filesystem::path(TC_TEST_DATA_DIR) / "ffprobe" / (name + ".json"));
    REQUIRE_FALSE(text.empty());
    auto info = parse_ffprobe_json(text, name);
    REQUIRE(info.has_value());
    return *info;
}

}  // namespace

TEST_CASE("ffprobe: iPhone clip with display matrix rotation, GPS and local creation date", "[ffmpeg]") {
    const auto info = parse_fixture("iphone_portrait");
    CHECK(info.duration_s == Approx(12.345));
    CHECK(info.coded_width == 1920);
    CHECK(info.coded_height == 1080);
    CHECK(info.rotation == 90);  // display matrix -90 = turn 90 degrees clockwise
    CHECK(info.display_width() == 1080);
    CHECK(info.display_height() == 1920);
    CHECK(info.fps == Approx(29.97).epsilon(0.001));
    CHECK(info.has_audio);
    CHECK(info.video_codec == "hevc");
    CHECK(info.recorded_at == "2026-07-01T02:15:22Z");  // 09:15:22 +07:00
    CHECK(info.make == "Apple");
    CHECK(info.model == "iPhone 13");
    REQUIRE(info.latitude.has_value());
    CHECK(*info.latitude == Approx(-8.0234));
    CHECK(*info.longitude == Approx(110.3456));
}

TEST_CASE("ffprobe: Android clip with legacy rotate tag and r_frame_rate fallback", "[ffmpeg]") {
    const auto info = parse_fixture("android_rotate_tag");
    CHECK(info.rotation == 180);
    CHECK(info.display_width() == 1280);
    CHECK(info.fps == Approx(30.0));
    CHECK(info.make == "Contoh");
    CHECK(info.model == "Ponsel X1");
    CHECK(info.recorded_at == "2026-07-01T03:00:00Z");
    CHECK(*info.latitude == Approx(7.5));
    CHECK(*info.longitude == Approx(-110.25));
}

TEST_CASE("ffprobe: MTS without recording time or camera name", "[ffmpeg]") {
    const auto info = parse_fixture("mts_no_time");
    CHECK(info.duration_s == Approx(8.48));
    CHECK(info.fps == Approx(25.0));
    CHECK_FALSE(info.recorded_at.has_value());
    CHECK_FALSE(info.make.has_value());
    CHECK(info.has_audio);
}

TEST_CASE("ffprobe: clip without audio; cover art is not the video; unset clock ignored", "[ffmpeg]") {
    const auto info = parse_fixture("action_cam_no_audio");
    CHECK_FALSE(info.has_audio);
    CHECK(info.coded_width == 3840);
    CHECK(info.fps == Approx(59.94).epsilon(0.001));
    CHECK_FALSE(info.recorded_at.has_value());  // 1970 = camera clock never set
    CHECK(info.model == "ContohCam X9");
}

TEST_CASE("ffprobe: unusable files are reported", "[ffmpeg]") {
    const auto dir = std::filesystem::path(TC_TEST_DATA_DIR) / "ffprobe";
    auto audio = parse_ffprobe_json(test::read_file(dir / "audio_only.json"), "lagu.m4a");
    REQUIRE_FALSE(audio);
    CHECK(audio.error().code == ErrorCode::Unsupported);
    auto zero = parse_ffprobe_json(test::read_file(dir / "zero_duration.json"), "rusak.mp4");
    REQUIRE_FALSE(zero);
    CHECK_THAT(zero.error().message, ContainsSubstring("rusak.mp4"));
    auto junk = parse_ffprobe_json("bukan json", "x.mov");
    REQUIRE_FALSE(junk);
    CHECK(junk.error().code == ErrorCode::Parse);
}

TEST_CASE("camera timestamps are normalised to UTC", "[ffmpeg][time]") {
    CHECK(normalize_timestamp("2026-07-01T09:15:22+0700") == "2026-07-01T02:15:22Z");
    CHECK(normalize_timestamp("2026-07-01T09:15:22+07:00") == "2026-07-01T02:15:22Z");
    CHECK(normalize_timestamp("2026-07-01T00:30:00-0330") == "2026-07-01T04:00:00Z");
    CHECK(normalize_timestamp("2026-07-01T02:15:22.123456Z") == "2026-07-01T02:15:22Z");
    CHECK(normalize_timestamp("2026-07-01 02:15:22") == "2026-07-01T02:15:22Z");
    CHECK(normalize_timestamp("2026-07-01T23:59:59+0700") == "2026-07-01T16:59:59Z");
    CHECK(normalize_timestamp("2026-07-01T01:00:00+0700") == "2026-06-30T18:00:00Z");
    CHECK_FALSE(normalize_timestamp("1904-01-01T00:00:00Z"));
    CHECK_FALSE(normalize_timestamp("2026-13-01T00:00:00Z"));
    CHECK_FALSE(normalize_timestamp("2026-07-01"));
    CHECK_FALSE(normalize_timestamp("2026-07-01T02:15:22 kemarin"));
    CHECK_FALSE(normalize_timestamp("2026-07-01T02:15:22+7"));
    CHECK(timestamp_to_unix("1999-12-31T23:59:59Z") == 946684799);
    CHECK(unix_to_timestamp(946684800) == "2000-01-01T00:00:00Z");
}

TEST_CASE("file times and the local date work with every standard library", "[time]") {
    test::TempDir dir;
    const auto file = dir.path() / "catatan.txt";
    const auto before = std::chrono::system_clock::now() - std::chrono::seconds{5};
    test::write_file(file, "x");
    const auto t = to_system_time(std::filesystem::last_write_time(file));
    CHECK((t > before && t < std::chrono::system_clock::now() + std::chrono::seconds{5}));

    // The local date is at most one day away from the UTC date.
    const auto local = timestamp_to_unix(today_local() + "T00:00:00Z");
    const auto utc = timestamp_to_unix(today_utc() + "T00:00:00Z");
    REQUIRE(local.has_value());
    REQUIRE(utc.has_value());
    constexpr std::int64_t kDay = 86400;
    CHECK(*local - *utc <= kDay);
    CHECK(*utc - *local <= kDay);
}

TEST_CASE("ISO 6709 locations", "[ffmpeg]") {
    auto a = parse_iso6709("+07.7956+110.3695+012.000/");
    REQUIRE(a);
    CHECK(a->first == Approx(7.7956));
    CHECK(a->second == Approx(110.3695));
    auto b = parse_iso6709("-33.8688+151.2093/");
    REQUIRE(b);
    CHECK(b->first == Approx(-33.8688));
    CHECK_FALSE(parse_iso6709("+95.0+10.0/"));
    CHECK_FALSE(parse_iso6709("utara"));
    CHECK_FALSE(parse_iso6709("+07.5/"));
}

TEST_CASE("ffmpeg -progress parsing", "[ffmpeg]") {
    FFmpegProgressParser parser(10.0);
    CHECK_FALSE(parser.feed("frame=10"));
    CHECK(parser.feed("out_time_us=2500000") == Approx(25.0));
    CHECK_FALSE(parser.feed("out_time_ms=2500000"));  // no progress, no report
    CHECK(parser.feed("out_time_ms=5000000") == Approx(50.0));
    CHECK_FALSE(parser.feed("out_time_us=N/A"));
    CHECK(parser.feed("out_time_us=99000000") == Approx(99.9));  // capped until "end"
    CHECK(parser.feed("progress=end") == Approx(100.0));
    FFmpegProgressParser unknown(0.0);
    CHECK_FALSE(unknown.feed("out_time_us=1000"));
    CHECK(unknown.feed("progress=end") == Approx(100.0));
}

TEST_CASE("ffmpeg/ffprobe argument lists match the golden files", "[ffmpeg][golden]") {
    ToolsConfig tools;
    {
        const auto diff = test::golden_mismatch("ffprobe", ffprobe_args(tools, "/footage/IMG_0001.MOV"));
        INFO(diff);
        CHECK(diff.empty());
    }
    {
        const auto diff = test::golden_mismatch(
            "proxy_with_audio", proxy_args(tools, "/footage/IMG_0001.MOV", "/work/p/proxy/c1.part.mp4", true));
        INFO(diff);
        CHECK(diff.empty());
    }
    {
        const auto diff = test::golden_mismatch(
            "proxy_without_audio", proxy_args(tools, "/footage/GX010001.MP4", "/work/p/proxy/c2.part.mp4", false));
        INFO(diff);
        CHECK(diff.empty());
    }
    {
        const auto diff =
            test::golden_mismatch("speech_audio", speech_audio_args(tools, "/footage/00001.MTS", "/work/p/tmp/c3.f32"));
        INFO(diff);
        CHECK(diff.empty());
    }
    tools.ffmpeg = "/opt/ffmpeg/bin/ffmpeg";
    CHECK(proxy_args(tools, "a", "b", true).front() == "/opt/ffmpeg/bin/ffmpeg");
}

TEST_CASE("FFmpegRunner reports progress, failures and missing programs", "[ffmpeg]") {
    test::FakeProcessRunner process;
    FFmpegRunner runner(process, ToolsConfig{});
    process.programs["ffmpeg"] = ProcessResult{0, "out_time_us=1000000\nprogress=continue\nprogress=end\n", ""};
    std::vector<double> seen;
    REQUIRE(runner.run({"ffmpeg", "-i", "x"}, 4.0, [&](double p) { seen.push_back(p); }, {}, "uji").has_value());
    CHECK(seen == std::vector<double>{25.0, 100.0});

    process.programs["ffmpeg"] = ProcessResult{1, "", "Invalid data found when processing input"};
    auto failed = runner.run({"ffmpeg"}, 1.0, nullptr, {}, "membuat proxy a.mov");
    REQUIRE_FALSE(failed);
    CHECK_THAT(failed.error().message, ContainsSubstring("membuat proxy a.mov"));
    CHECK_THAT(failed.error().detail, ContainsSubstring("Invalid data"));

    process.programs.clear();
    auto missing = runner.run({"ffmpeg"}, 1.0, nullptr, {}, "x");
    REQUIRE_FALSE(missing);
    CHECK_THAT(missing.error().message, ContainsSubstring("travelcut doctor"));
    auto probe_missing = runner.probe("/footage/a.mov");
    REQUIRE_FALSE(probe_missing);
    CHECK(probe_missing.error().code == ErrorCode::NotFound);

    process.programs["ffprobe"] = ProcessResult{1, "", "moov atom not found"};
    auto broken = runner.probe("/footage/a.mov");
    REQUIRE_FALSE(broken);
    CHECK_THAT(broken.error().message, ContainsSubstring("a.mov"));

    std::stop_source stop;
    stop.request_stop();
    process.programs["ffmpeg"] = ProcessResult{0, "", ""};
    auto cancelled = runner.run({"ffmpeg"}, 1.0, nullptr, stop.get_token(), "x");
    REQUIRE_FALSE(cancelled);
    CHECK(cancelled.error().code == ErrorCode::Cancelled);
}
