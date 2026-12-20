#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "app/Api.hpp"
#include "app/NarrationService.hpp"
#include "app/ServerSecurity.hpp"
#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "support/StageFixture.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kLoudnormLog = R"([Parsed_loudnorm_5 @ 0x1]
{
	"input_i" : "-31.20",
	"input_tp" : "-12.00",
	"input_lra" : "4.10",
	"input_thresh" : "-41.50",
	"output_i" : "-20.10",
	"output_tp" : "-2.10",
	"output_lra" : "3.90",
	"output_thresh" : "-30.40",
	"normalization_type" : "linear",
	"target_offset" : "0.10"
}
)";

// A 16-bit mono 48 kHz WAV header with `seconds` of silence.
std::string wav(double seconds) {
    const auto samples = static_cast<std::uint32_t>(seconds * 48000.0);
    const std::uint32_t data = samples * 2;
    std::string out;
    const auto u32 = [&out](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            out.push_back(static_cast<char>((v >> (8 * i)) & 0xFFU));
        }
    };
    const auto u16 = [&out](std::uint16_t v) {
        out.push_back(static_cast<char>(v & 0xFFU));
        out.push_back(static_cast<char>(v >> 8U));
    };
    out += "RIFF";
    u32(36 + data);
    out += "WAVEfmt ";
    u32(16);
    u16(1);
    u16(1);
    u32(48000);
    u32(96000);
    u16(2);
    u16(16);
    out += "data";
    u32(data);
    out.append(data, '\0');
    return out;
}

models::Segment seg(const std::string& id, const std::string& clip, double start, double end) {
    models::Segment s;
    s.id = id;
    s.clip_id = clip;
    s.start_s = start;
    s.end_s = end;
    s.reason = "momen bagus";
    return s;
}

struct StudioFixture : test::StageFixture {
    test::FakeProcessRunner process;
    double recording_s{6.0};
    std::vector<std::vector<std::string>> ffmpeg_calls;
    JobManager jobs{
        paths, [](const models::Job&, const ProgressCallback&, const std::stop_token&) -> Result<void> { return {}; }};
    Api api{ApiDeps{paths,
                    jobs,
                    [this]() -> Result<Config> { return config; },
                    [](const Config&) { return DoctorReport{}; },
                    [](const Config&, const std::string&, const RenderOptions&) { return std::vector<StageState>{}; },
                    [] { return ServerInfo{}; },
                    dir.path(),
                    {},
                    std::nullopt,
                    nullptr,
                    &process}};

    StudioFixture() {
        process.handler = [this](const std::vector<std::string>& argv) -> std::optional<Result<ProcessResult>> {
            ffmpeg_calls.push_back(argv);
            const auto& out = argv.back();
            if (out.ends_with(".wav")) {
                test::write_file(out, wav(recording_s));
            }
            return ProcessResult{0, "", kLoudnormLog};
        };
        models::ClipList clips;
        for (const auto& [id, device, w] :
             {std::tuple{"a", "HP", 1920}, std::tuple{"b", "GoPro", 1920}, std::tuple{"c", "HP", 1920}}) {
            models::Clip c;
            c.id = id;
            c.source_path = (footage / (std::string(id) + ".mp4")).string();
            c.duration_s = 40.0;
            c.width = w;
            c.height = 1080;
            c.has_audio = true;
            c.device = device;
            clips.clips.push_back(c);
        }
        REQUIRE(save_document(project_dir() / "clips.json", clips));
        models::Transcript t;
        t.clips.push_back(models::ClipTranscript{"a", {{0.0, 9.0, "halo semuanya", {}}}});
        REQUIRE(save_document(project_dir() / "transcript.json", t));
    }

    ApiResponse call(const std::string& method, const std::string& path, const std::string& body = "",
                     std::map<std::string, std::string> query = {}) {
        return api.handle(ApiRequest{method, path, std::move(query), body});
    }

    static json body(const ApiResponse& r) { return json::parse(r.body); }

    // Three 40 s clips: target 72 s (hook ~4 s, spot ~48 s, penutup 20 s).
    void save_plan() {
        models::EditPlan plan;
        plan.format = "panduan_keluarga";
        plan.target_duration_s = 72.0;
        plan.sections = {
            {"hook", "Hook", "Bab hook", "hangat_keluarga", {seg("hook-1", "a", 0, 4)}},
            {"spot", "Spot", "Bab spot", "hangat_keluarga", {seg("spot-1", "a", 4, 40), seg("spot-2", "b", 0, 12)}},
            {"penutup", "Penutup", "Bab penutup", "hangat_keluarga", {seg("penutup-1", "c", 0, 20)}}};
        REQUIRE(save_document(project_dir() / "edit_plan.panduan_keluarga.json", plan));
        REQUIRE(save_document(project_dir() / "edit_plan.panduan_keluarga.ai.json", plan));
    }
};

}  // namespace

TEST_CASE("narration API: record, clean, level, place, move, reprocess and delete", "[api][narration]") {
    StudioFixture f;
    f.save_plan();

    auto r = f.call("POST", "/api/projects/trip/narration", "rekaman-webm",
                    {{"slot", "intro"}, {"label", "sambutan"}, {"ext", "webm"}});
    INFO(r.body);
    REQUIRE(r.status == 201);
    const auto take = StudioFixture::body(r);
    CHECK(take.at("id") == "intro-1");
    CHECK(take.at("duration_s") == 6.0);
    CHECK(take.at("noise_filter") == "afftdn");
    CHECK(take.at("url") == "/media/trip/narration/intro-1.wav");
    CHECK(fs::exists(f.project_dir() / "narration" / "intro-1.raw.webm"));
    CHECK(fs::exists(f.project_dir() / "narration" / "intro-1.wav"));
    // The clip speech level is measured first (clip a has speech), then the noise floor, then the
    // two loudnorm passes.
    REQUIRE(f.ffmpeg_calls.size() == 4);
    CHECK_THAT(f.ffmpeg_calls[1][std::ranges::find(f.ffmpeg_calls[1], "-af") - f.ffmpeg_calls[1].begin() + 1],
               ContainsSubstring("RMS_trough"));
    CHECK(std::ranges::find(f.ffmpeg_calls[0], "-ss") != f.ffmpeg_calls[0].end());
    const auto& apply = f.ffmpeg_calls[3];
    CHECK_THAT(apply[std::ranges::find(apply, "-af") - apply.begin() + 1], ContainsSubstring("afftdn"));
    CHECK_THAT(apply[std::ranges::find(apply, "-af") - apply.begin() + 1],
               ContainsSubstring("loudnorm=I=-30:TP=-2:LRA=11:measured_I=-31.2"));
    CHECK(take.at("target_lufs") == -30.0);  // the clips' -31.2 LUFS, kept inside the allowed range

    // The reference level is kept: the second take does not measure the clips again.
    f.ffmpeg_calls.clear();
    r = f.call("POST", "/api/projects/trip/narration", "x", {{"slot", "penutup"}, {"ext", "ogg"}, {"filter", "tanpa"}});
    REQUIRE(r.status == 201);
    CHECK(f.ffmpeg_calls.size() == 2);

    CHECK(f.call("POST", "/api/projects/trip/narration", "x", {{"ext", "exe"}}).status == 400);
    CHECK(f.call("POST", "/api/projects/trip/narration", "", {{"ext", "webm"}}).status == 400);
    CHECK(f.call("POST", "/api/projects/trip/narration", "x", {{"ext", "webm"}, {"slot", "x"}}).status == 400);
    r = f.call("POST", "/api/projects/trip/narration", "x", {{"ext", "webm"}, {"filter", "arnndn"}});
    CHECK(r.status == 404);
    CHECK_THAT(r.body, ContainsSubstring(".rnnn"));
    f.recording_s = 0.2;
    CHECK_THAT(f.call("POST", "/api/projects/trip/narration", "x", {{"ext", "webm"}}).body,
               ContainsSubstring("terlalu pendek"));
    f.recording_s = 6.0;

    // Place: intro goes to the section after the hook, with a quiet picture.
    r = f.call("PUT", "/api/projects/trip/narration/intro-1/place", "{}");
    INFO(r.body);
    REQUIRE(r.status == 200);
    auto plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.panduan_keluarga.json");
    REQUIRE(plan);
    const auto& placed = plan->sections[1].segments[0];
    CHECK(placed.kind == models::SegmentKind::Narration);
    CHECK(placed.end_s - placed.start_s == 6.0);
    CHECK(placed.clip_id != "a");  // clip a has speech in its first seconds and is used already
    // The AI's first plan is never touched.
    auto ai = load_document<models::EditPlan>(f.project_dir() / "edit_plan.panduan_keluarga.ai.json");
    CHECK(ai->sections[1].segments.size() == 2);

    auto overview = StudioFixture::body(f.call("GET", "/api/projects/trip/narration"));
    CHECK(overview.at("takes").size() == 2);
    CHECK(overview.at("takes")[0].at("place").at("section_id") == "spot");
    CHECK(overview.at("sections").size() == 3);
    CHECK(overview.at("rnnoise_available") == false);

    // Move it to the end of the closing section, on a chosen clip.
    r = f.call("PUT", "/api/projects/trip/narration/intro-1/place",
               R"({"section_id":"penutup","position":1,"clip_id":"b","start_s":30})");
    INFO(r.body);
    REQUIRE(r.status == 200);
    plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.panduan_keluarga.json");
    const auto& moved = plan->sections[2].segments.back();
    CHECK(moved.narration_id == "intro-1");
    CHECK(moved.start_s == 30.0);
    CHECK(f.call("PUT", "/api/projects/trip/narration/intro-1/place", R"({"clip_id":"zzz"})").status == 404);
    CHECK(f.call("PUT", "/api/projects/trip/narration/hilang/place", "{}").status == 404);

    // A longer reprocessed take keeps its place and follows the new length.
    f.recording_s = 7.0;
    r = f.call("POST", "/api/projects/trip/narration/intro-1/reprocess", R"({"filter":"tanpa"})");
    REQUIRE(r.status == 200);
    CHECK(StudioFixture::body(r).at("noise_filter") == "tanpa");
    plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.panduan_keluarga.json");
    CHECK(plan->sections[2].segments.back().end_s - plan->sections[2].segments.back().start_s == 7.0);
    CHECK(f.call("POST", "/api/projects/trip/narration/intro-1/reprocess", R"({"filter":"x"})").status == 400);

    CHECK(f.call("DELETE", "/api/projects/trip/narration/intro-1/place").status == 200);
    CHECK(f.call("DELETE", "/api/projects/trip/narration/intro-1/place").status == 404);
    REQUIRE(f.call("PUT", "/api/projects/trip/narration/intro-1/place", "{}").status == 200);
    CHECK(f.call("DELETE", "/api/projects/trip/narration/intro-1").status == 200);
    CHECK_FALSE(fs::exists(f.project_dir() / "narration" / "intro-1.wav"));
    plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.panduan_keluarga.json");
    for (const auto& s : plan->sections) {
        for (const auto& sg : s.segments) {
            CHECK(sg.kind == models::SegmentKind::Clip);
        }
    }
    CHECK(f.call("DELETE", "/api/projects/trip/narration/intro-1").status == 404);
    CHECK(f.call("GET", "/api/projects/hilang/narration").status == 404);
}

TEST_CASE("colour API: measure, choose the reference, switch off, before/after previews", "[api][color]") {
    StudioFixture f;
    CHECK(StudioFixture::body(f.call("GET", "/api/projects/trip/color")).at("devices").empty());  // no analysis yet
    CHECK(f.call("POST", "/api/projects/trip/color/preview").status == 404);

    fs::create_directories(f.project_dir() / "keyframes");
    models::SceneList scenes;
    for (const auto& [clip, b, g, r] :
         {std::tuple{"a", 90, 140, 200}, std::tuple{"b", 170, 150, 150}, std::tuple{"c", 92, 138, 198}}) {
        cv::Mat img(90, 160, CV_8UC3, cv::Scalar(b, g, r));
        cv::randn(img, cv::Scalar(b, g, r), cv::Scalar(15, 15, 15));
        const auto rel = std::string("keyframes/") + clip + ".jpg";
        REQUIRE(cv::imwrite((f.project_dir() / rel).string(), img));
        models::Scene s;
        s.id = std::string(clip) + "-1";
        s.clip_id = clip;
        s.end_s = 10.0;
        s.keyframes = {{5.0, rel, 100.0, false}};
        scenes.scenes.push_back(s);
    }
    REQUIRE(save_document(f.project_dir() / "scenes.json", scenes));

    auto r = f.call("GET", "/api/projects/trip/color");
    INFO(r.body);
    auto match = StudioFixture::body(r);
    CHECK(match.at("reference_device") == "HP");  // two clips
    CHECK(match.at("active") == true);
    CHECK(match.at("devices").size() == 2);
    for (const auto& d : match.at("devices")) {
        CHECK((d.at("device") == "HP") == d.at("filter").get<std::string>().empty());
    }

    r = f.call("PATCH", "/api/projects/trip/color", R"({"reference_device":"GoPro"})");
    REQUIRE(r.status == 200);
    match = StudioFixture::body(r);
    CHECK(match.at("reference_chosen") == true);
    CHECK(f.call("PATCH", "/api/projects/trip/color", R"({"reference_device":"Kamera lain"})").status == 404);
    // The choice survives a new measurement.
    match = StudioFixture::body(f.call("PATCH", "/api/projects/trip/color", R"({"remeasure":true})"));
    CHECK(match.at("reference_device") == "GoPro");

    r = f.call("POST", "/api/projects/trip/color/preview");
    INFO(r.body);
    REQUIRE(r.status == 200);
    const auto previews = StudioFixture::body(r).at("previews");
    REQUIRE(previews.size() == 2);
    const auto url = previews[0].at("after").get<std::string>();
    CHECK(url.starts_with("/media/trip/color/"));
    CHECK(resolve_media_path(f.paths, url).has_value());

    match = StudioFixture::body(f.call("PATCH", "/api/projects/trip/color", R"({"enabled":false})"));
    CHECK(match.at("active") == false);
    CHECK(f.call("GET", "/api/projects/hilang/color").status == 404);
}

TEST_CASE("brand API: logo, videos, fonts only with a free licence, settings refuse other fonts", "[api][brand]") {
    StudioFixture f;
    auto brand = StudioFixture::body(f.call("GET", "/api/brand"));
    CHECK(brand.at("logo").is_null());
    CHECK(brand.at("fonts").empty());

    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + "data";
    CHECK(f.call("POST", "/api/brand/logo", "GIF89a").status == 422);
    auto r = f.call("POST", "/api/brand/logo", png);
    REQUIRE(r.status == 201);
    CHECK(StudioFixture::body(r).at("logo") == "/media/_brand/logo.png");
    CHECK(resolve_media_path(f.paths, "/media/_brand/logo.png").has_value());
    CHECK_FALSE(resolve_media_path(f.paths, "/media/_brand/fonts/x.ttf").has_value());

    REQUIRE(f.call("POST", "/api/brand/intro", "movie", {{"ext", "mov"}}).status == 201);
    REQUIRE(f.call("POST", "/api/brand/intro", "movie", {{"ext", "MP4"}}).status == 201);
    CHECK_FALSE(fs::exists(f.paths.brand_dir() / "intro.mov"));  // only one intro at a time
    CHECK(StudioFixture::body(f.call("GET", "/api/brand")).at("intro") == "/media/_brand/intro.mp4");
    CHECK(f.call("POST", "/api/brand/outro", "movie", {{"ext", "gif"}}).status == 422);
    CHECK(f.call("POST", "/api/brand/lain", "x").status == 404);
    CHECK(f.call("POST", "/api/brand/logo", "").status == 422);

    // A font without its licence is refused; a licence that is not a free one too.
    r = f.call("POST", "/api/brand/font", "font", {{"name", "Nunito-Black.ttf"}});
    CHECK(r.status == 422);
    CHECK_THAT(r.body, ContainsSubstring("lisensinya"));
    CHECK(f.call("POST", "/api/brand/font_license", "All rights reserved.", {{"font", "Nunito-Black.ttf"}}).status ==
          422);
    REQUIRE(
        f.call("POST", "/api/brand/font_license", "SIL OPEN FONT LICENSE Version 1.1", {{"font", "Nunito-Black.ttf"}})
            .status == 201);
    r = f.call("POST", "/api/brand/font", "font", {{"name", "Nunito-Black.ttf"}});
    REQUIRE(r.status == 201);
    const auto fonts = StudioFixture::body(r).at("fonts");
    REQUIRE(fonts.size() == 1);
    CHECK(fonts[0].at("usable") == true);
    CHECK(f.call("POST", "/api/brand/font", "font", {{"name", "../x.ttf"}}).status == 422);

    // Settings accept the brand font, and refuse a font that is not there or has no licence.
    CHECK(f.call("PUT", "/api/settings", R"({"style":{"fonts":{"title":"Nunito-Black.ttf"}}})").status == 200);
    r = f.call("PUT", "/api/settings", R"({"style":{"fonts":{"body":"Arial.ttf"}}})");
    CHECK(r.status == 422);
    CHECK_THAT(r.body, ContainsSubstring("halaman Brand"));
    CHECK(StudioFixture::body(f.call("GET", "/api/brand")).at("style_fonts").at("title") == "Nunito-Black.ttf");

    CHECK(f.call("DELETE", "/api/brand/font", "", {{"name", "Nunito-Black.ttf"}}).status == 200);
    CHECK_FALSE(fs::exists(f.paths.brand_dir() / "fonts" / "Nunito-Black.license.txt"));
    CHECK(f.call("DELETE", "/api/brand/font", "", {{"name", "Nunito-Black.ttf"}}).status == 404);
    CHECK(f.call("DELETE", "/api/brand/intro").status == 200);
    CHECK(f.call("DELETE", "/api/brand/logo").status == 200);
    CHECK(StudioFixture::body(f.call("GET", "/api/brand")).at("logo").is_null());
    CHECK(f.call("DELETE", "/api/brand/lain").status == 404);
}
