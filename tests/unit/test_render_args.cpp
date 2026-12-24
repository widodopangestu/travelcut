#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Cards.hpp"
#include "services/Magick.hpp"
#include "services/NarrationAudio.hpp"
#include "services/RenderArgs.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

void golden(const std::string& name, const std::vector<std::string>& args) {
    const auto diff = test::golden_mismatch(name, args);
    INFO(diff);
    CHECK(diff.empty());
}

RenderSettings full_hd(VideoEncoder encoder = VideoEncoder::X264) {
    return render_settings("16:9", false, encoder, models::Theme::Beach);
}

}  // namespace

TEST_CASE("render settings follow the aspect, preview and theme", "[render][args]") {
    const auto hd = full_hd();
    CHECK(hd.width == 1920);
    CHECK(hd.height == 1080);
    CHECK(hd.fps == 30);
    CHECK_THAT(hd.color_filter, ContainsSubstring("saturation=1.12"));
    const auto preview = render_settings("16:9", true, VideoEncoder::X264, models::Theme::Mountain);
    CHECK(preview.width == 640);
    CHECK(preview.height == 360);
    CHECK_THAT(preview.color_filter, ContainsSubstring("bm=0.03"));
    const auto shorts = render_settings("9:16", false, VideoEncoder::Nvenc, models::Theme::Other);
    CHECK(shorts.width == 1080);
    CHECK(shorts.height == 1920);
    CHECK(shorts.color_filter.empty());
    CHECK(color_preset_name(models::Theme::Beach) == "pantai_cerah");
    CHECK(color_preset_name(models::Theme::Mountain) == "gunung_sejuk");
    CHECK(color_preset_name(models::Theme::Other).empty());
    CHECK(encoder_name(VideoEncoder::Nvenc) == "h264_nvenc");
    CHECK(overlay_margin_x(hd) == 115);
    CHECK(overlay_bottom_y(hd) == 929);
}

TEST_CASE("render argument lists match the golden files", "[render][args][golden]") {
    ToolsConfig tools;
    const SegmentSource landscape{
        "/footage/IMG_0001.MOV", 12.25, 4.5, 3840, 2160, true, std::nullopt, "", std::nullopt};
    const SegmentSource vertical{"/footage/VID_0002.mp4", 0.0, 3.0, 1080, 1920, true, std::nullopt, "", std::nullopt};
    const SegmentSource silent{"/footage/GOPR0003.MP4", 5.0, 2.0, 1440, 1080, false, std::nullopt, "", std::nullopt};
    golden("render_segment", segment_args(tools, full_hd(), landscape, std::nullopt, "/work/p/render/seg-001.mkv"));
    golden("render_segment_vertical_text",
           segment_args(tools, full_hd(), vertical, TextOverlay{"/work/p/render/text-1.png", 0.5, 2.7},
                        "/work/p/render/seg-002.mkv"));
    golden("render_segment_silent_nvenc",
           segment_args(tools, render_settings("16:9", true, VideoEncoder::Nvenc, models::Theme::Other), silent,
                        std::nullopt, "/work/p/render/seg-003.mkv"));
    golden("render_concat", concat_args(tools, "/work/p/render/section-01.txt", "/work/p/render/section-01.mkv"));

    FinalInputs in;
    in.sections = {"/work/p/render/section-01.mkv", "/work/p/render/section-02.mkv", "/work/p/render/section-03.mkv"};
    in.section_lengths = {10.0, 30.0, 22.0};
    in.transition_s = 0.5;
    in.music = {{"/music/library/ceria.mp3", 0.0, 0.0, 39.5, -18.0, -10.0},
                {"/music/library/tenang.mp3", 3.0, 39.0, 22.0, -20.0, -12.0}};
    golden("render_final_music", final_args(tools, in, full_hd(), "/work/p/render/timeline.mkv"));

    FinalInputs plain = in;
    plain.music.clear();
    plain.transition_s = 0.0;
    plain.subtitles_file = "subtitles.srt";
    golden("render_final_plain_subtitles",
           final_args(tools, plain, render_settings("16:9", true, VideoEncoder::X264, models::Theme::Other),
                      "/work/p/render/timeline.mkv"));

    golden("render_loudnorm_measure", loudnorm_measure_args(tools, "/work/p/render/timeline.mkv"));
    LoudnormMeasurement m{-27.61, -9.37, 7.4, -38.12, 0.58, std::nullopt, std::nullopt, std::nullopt};
    golden("render_loudnorm_apply",
           loudnorm_apply_args(tools, "/work/p/render/timeline.mkv", m, 61.0, "/work/p/out.mp4"));
    golden("render_nvenc_probe", nvenc_probe_args(tools));
    golden("magick_location_text",
           location_text_args(tools, "Pantai Contohsari", TextImageStyle{"#FFFFFF", "DejaVu-Sans-Bold", 54, 1152},
                              "/work/p/render/text-1.png"));
}

TEST_CASE("narration, camera colour and brand arguments match the golden files", "[render][args][golden][brand]") {
    ToolsConfig tools;
    SegmentSource narrated{"/footage/IMG_0004.MOV", 3.0, 6.5, 1920, 1080, true, std::nullopt, "", std::nullopt};
    narrated.voice = "/work/p/narration/intro-1.wav";
    narrated.color_fix =
        "lutrgb=r='clip(val*1.1000-8.000,0,255)':g='clip(val*1.0000+0.000,0,255)':b='clip(val*0.9000+12.000,0,255)'";
    golden("render_segment_narration",
           segment_args(tools, full_hd(), narrated, std::nullopt, "/work/p/render/seg-004.mkv"));
    SegmentSource quiet = narrated;
    quiet.has_audio = false;
    quiet.color_fix.clear();
    const auto quiet_filter = segment_filter(full_hd(), quiet, TextOverlay{"/work/p/render/text-1.png", 0.5, 4.0});
    CHECK_THAT(quiet_filter, ContainsSubstring("[ca];[2:a]"));  // the voice comes after the text picture
    CHECK(quiet_filter.find("lutrgb") == std::string::npos);

    FinalInputs in;
    in.sections = {"/work/p/render/section-01.mkv", "/work/p/render/section-02.mkv"};
    in.section_lengths = {10.0, 40.0};
    in.transition_s = 0.5;
    in.end_screen_s = 20.0;
    in.end_screen_video = "/data/brand/outro.mp4";
    in.end_screen_image = "/data/brand/end_screen.png";  // the outro video wins
    in.logo = BrandLogo{"/data/brand/logo.png", false, 9.5, kLogoSeconds};
    golden("render_final_brand_logo", final_args(tools, in, full_hd(), "/work/p/render/timeline.mkv"));

    FinalInputs animated = in;
    animated.end_screen_video.reset();
    animated.end_screen_image.reset();
    animated.logo = BrandLogo{"/data/brand/intro.mov", true, 9.5, 3.0};
    golden("render_final_brand_intro", final_args(tools, animated, full_hd(), "/work/p/render/timeline.mkv"));
    CHECK(logo_width(full_hd()) == 268);
    CHECK(logo_margin(full_hd()) == 43);

    const std::string clean = narration_clean_filter(models::NoiseFilter::Afftdn, "", -37.7);
    CHECK_THAT(clean, ContainsSubstring("highpass=f=80,afftdn=nr=15:nf=-36"));
    CHECK_THAT(narration_clean_filter(models::NoiseFilter::Afftdn, "", -95.0), ContainsSubstring("nf=-80"));
    CHECK_THAT(narration_clean_filter(models::NoiseFilter::Afftdn, "", -3.0), ContainsSubstring("nf=-20"));
    golden("narration_noise_floor", noise_floor_args(tools, "/work/p/narration/intro-1.raw.webm"));
    CHECK(parse_noise_floor("[Parsed_astats_3 @ 0x1] RMS level dB: -30.117\n[Parsed_astats_3 @ 0x1] RMS trough dB: "
                            "-37.704353\n") == -37.704353);
    // Regression: ffmpeg 9 writes "through" instead of "trough".
    CHECK(parse_noise_floor("RMS level dB: -30.069153\nRMS through dB: -37.320410\n") == -37.320410);
    // No pause in the recording: the quietest moment is speech, not noise.
    CHECK_FALSE(parse_noise_floor("RMS level dB: -21.0\nRMS trough dB: -21.3\n").has_value());
    CHECK_FALSE(parse_noise_floor("RMS level dB: -30.0\nRMS trough dB: -inf\n").has_value());
    CHECK_FALSE(parse_noise_floor("RMS trough dB: -40.0\n").has_value());
    CHECK_FALSE(parse_noise_floor("tidak ada").has_value());
    CHECK_THAT(narration_clean_filter(models::NoiseFilter::Arnndn, "std.rnnn"), ContainsSubstring("arnndn=m=std.rnnn"));
    CHECK(narration_clean_filter(models::NoiseFilter::None, "").ends_with("highpass=f=80"));
    golden("narration_measure", narration_measure_args(tools, "/work/p/narration/intro-1.raw.webm", clean, -18.0));
    LoudnormMeasurement m{-27.4, -6.1, 5.2, -37.6, 0.3, std::nullopt, std::nullopt, std::nullopt};
    golden("narration_apply", narration_apply_args(tools, "/work/p/narration/intro-1.raw.webm", clean, -18.0, m,
                                                   "/work/p/narration/intro-1.wav"));
    golden("speech_level", speech_level_args(tools, "/footage/IMG_0001.MOV", 12.0, 30.0));
}

TEST_CASE("Shorts crop wide clips and cards sit in the middle", "[render][args][golden][crop]") {
    ToolsConfig tools;
    const auto vertical = render_settings("9:16", false, VideoEncoder::X264, models::Theme::Beach);
    SegmentSource wide{"/footage/IMG_0001.MOV", 12.25, 4.5, 3840, 2160, true, std::nullopt, "", std::nullopt};
    CHECK(scaled_width(vertical, wide) == 3414);
    wide.crop = std::vector<CropKey>{{0.0, 0.3}, {2.0, 0.45}};
    golden("render_segment_crop",
           segment_args(tools, vertical, wide, TextOverlay{"/work/p/render/card-1.png", 0.5, 4.2, OverlayPlace::Center},
                        "/work/p/render/seg-004.mkv"));
    golden("crop_frames", crop_frames_args(tools, wide, 2.0, "/work/p/render/crop-1/f%04d.jpg"));

    models::Costs costs;
    costs.items = {{models::CostCategory::Transport, "Bensin", 300000, std::nullopt},
                   {models::CostCategory::Ticket, "Tiket", 40000, 4}};
    costs.people = 4;
    const auto card = cost_card(costs);
    REQUIRE(card.has_value());
    golden("magick_card", card_args(tools, *card, CardStyle{"DejaVu-Sans-Bold", "#FFFFFF", "#FFC107"}, 1920, 1080,
                                    "/work/p/render/card-1.png"));
    // Text typed by the family is escaped: "@file" must never make ImageMagick read a file.
    models::KidsRating kids;
    kids.kids = {{"@/etc/passwd", std::nullopt, {5, 5, 5, 1}, "100% seru"}};
    const auto escaped = card_args(tools, *kids_card(kids), CardStyle{}, 1920, 1080, "/t.png");
    CHECK(std::ranges::find(escaped, "\\@/etc/passwd") != escaped.end());
    CHECK(std::ranges::find(escaped, "@/etc/passwd") == escaped.end());
    CHECK(std::ranges::find(escaped, "-font") == escaped.end());
    const auto hd = card_size(*card, 1920, 1080);
    const auto tall = card_size(*card, 1080, 1920);
    CHECK(hd.width > 0);
    CHECK(hd.height < 1080);
    CHECK(tall.width <= 1080);
}

TEST_CASE("one section is not cross-faded and a single song is not mixed", "[render][args]") {
    FinalInputs in;
    in.sections = {"/a.mkv"};
    in.section_lengths = {12.0};
    in.transition_s = 0.5;
    in.music = {{"/m.mp3", 0.0, 0.0, 12.0, -18.0, -10.0}};
    const auto g = final_filter(in, full_hd());
    CHECK_THAT(g, !ContainsSubstring("xfade"));
    CHECK_THAT(g, ContainsSubstring("[0:v]format=yuv420p[vout]"));
    CHECK_THAT(g, ContainsSubstring("[m0]anull[music]"));
    CHECK_THAT(g, ContainsSubstring("sidechaincompress"));
}

TEST_CASE("silent audio skips loudnorm instead of failing", "[render][args]") {
    LoudnormMeasurement silent{-std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity(),
                               0.0,
                               -70.0,
                               0.0,
                               std::nullopt,
                               std::nullopt,
                               std::nullopt};
    const auto args = loudnorm_apply_args(ToolsConfig{}, "/t.mkv", silent, 10.0, "/o.mp4");
    CHECK(std::ranges::find(args, "-af") == args.end());
    CHECK(std::ranges::find(args, "-map_metadata") != args.end());
}

TEST_CASE("loudnorm measurements are read from ffmpeg's log", "[render][args]") {
    const std::string log = R"([Parsed_loudnorm_0 @ 0x1]
{
	"input_i" : "-27.61",
	"input_tp" : "-9.37",
	"input_lra" : "7.40",
	"input_thresh" : "-38.12",
	"output_i" : "-14.02",
	"output_tp" : "-1.51",
	"output_lra" : "6.10",
	"output_thresh" : "-24.50",
	"normalization_type" : "linear",
	"target_offset" : "0.58"
}
)";
    auto m = parse_loudnorm("Input #0, matroska...\n" + log);
    REQUIRE(m.has_value());
    CHECK(m->input_i == Approx(-27.61));
    CHECK(m->input_thresh == Approx(-38.12));
    CHECK(m->target_offset == Approx(0.58));
    CHECK(*m->output_i == Approx(-14.02));
    CHECK(*m->output_tp == Approx(-1.51));

    auto silent = parse_loudnorm(R"({"input_i" : "-inf", "input_tp" : "-inf", "input_lra" : "0.00",
        "input_thresh" : "-70.00", "target_offset" : "0.00"})");
    REQUIRE(silent.has_value());
    CHECK(std::isinf(silent->input_i));
    CHECK_FALSE(silent->output_i.has_value());

    CHECK_FALSE(parse_loudnorm("tidak ada json").has_value());
    CHECK_FALSE(parse_loudnorm(R"({"input_i" : "-20" )").has_value());
    CHECK_FALSE(parse_loudnorm(R"({"input_i" : "-20"})").has_value());  // fields missing
}

TEST_CASE("music cues become spans; a song that plays on is one span", "[render][music]") {
    models::MusicPlan plan;
    plan.cues = {{"hook", "a", 0.0, -18.0, -10.0},
                 {"isi", "a", 9.5, -18.0, -10.0},  // continues song a
                 {"penutup", "b", 0.0, -20.0, -12.0},
                 {"hilang", "c", 0.0, -18.0, -10.0}};
    const std::vector<models::RenderedSection> sections = {
        {"hook", "", 0.0, 10.0}, {"isi", "", 9.5, 40.0}, {"penutup", "", 39.5, 62.0}};
    const auto spans = music_spans(plan, sections, {"/a.mp3", "/a.mp3", "/b.mp3", "/c.mp3"});
    REQUIRE(spans.size() == 2);
    CHECK(spans[0].file == "/a.mp3");
    CHECK(spans[0].length_s == Approx(40.0));
    CHECK(spans[1].at_s == Approx(39.5));
    CHECK(spans[1].length_s == Approx(22.5));
    CHECK(spans[1].volume_db == -20.0);
}

TEST_CASE("ducking ratio grows with the wanted reduction", "[render][music]") {
    CHECK(ducking_ratio(-10.0) == Approx(2.0));
    CHECK(ducking_ratio(-15.0) == Approx(4.0));
    CHECK(ducking_ratio(0.0) == Approx(1.5));
    CHECK(ducking_ratio(-40.0) == Approx(20.0));
}

TEST_CASE("ImageMagick text is escaped", "[render][magick]") {
    CHECK(magick_text("Pantai 100% Indah") == "Pantai 100%% Indah");
    CHECK(magick_text("@/etc/passwd") == "\\@/etc/passwd");
    CHECK(magick_text("a\\nb") == "a\\\\nb");
    CHECK(magick_text("baris\nbaru") == "baris baru");
    CHECK_FALSE(default_text_font().empty());
    const auto args = location_text_args(ToolsConfig{}, "X", TextImageStyle{"#FFF", "", 20, 300}, "/t.png");
    CHECK(std::ranges::find(args, "-font") == args.end());
}
