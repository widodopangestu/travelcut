// Music choice and render with the real ffmpeg on synthetic clips (preview size, so it is quick).

#include <format>
#include <sstream>
#include <thread>

#include <opencv2/imgcodecs.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/NarrationService.hpp"
#include "core/Brand.hpp"
#include "core/ColorMatch.hpp"
#include "core/Document.hpp"
#include "core/Narration.hpp"
#include "core/QualityChecker.hpp"
#include "core/TimeUtil.hpp"
#include "services/FFmpeg.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"
#include "services/llm/LlmCall.hpp"
#include "services/llm/ManualTasks.hpp"
#include "stages/IngestStage.hpp"
#include "stages/MusicStage.hpp"
#include "stages/OutputStages.hpp"
#include "stages/PublishStages.hpp"
#include "stages/QualityStage.hpp"
#include "stages/RenderStage.hpp"
#include "stages/ShortsPlanStage.hpp"
#include "support/StageFixture.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

ProcessResult run(std::vector<std::string> args) {
    ReprocProcessRunner runner;
    auto r = runner.run(args, ProcessOptions::with_timeout(std::chrono::seconds(180)));
    REQUIRE(r.has_value());
    return *r;
}

void ffmpeg(std::vector<std::string> args) {
    args.insert(args.begin(), {"ffmpeg", "-hide_banner", "-nostdin", "-y", "-loglevel", "error"});
    const auto r = run(args);
    INFO(r.err);
    REQUIRE(r.exit_code == 0);
}

bool magick_available() {
    ReprocProcessRunner runner;
    auto r = runner.run({"magick", "-version"}, ProcessOptions::with_timeout(std::chrono::seconds(30)));
    return r && r->exit_code == 0 && r->out.find("ImageMagick 7") != std::string::npos;
}

// Integrated loudness and every format/stream tag of a rendered file.
struct Measured {
    double lufs{0.0};
    std::string tags;
    int width{0};
    int height{0};
    double duration{0.0};
    double video_s{0.0};  // decoded length of each stream: the sound must last as long as the picture
    double audio_s{0.0};
};

// Last packet end of the first stream of `kind` ("v" or "a"), in seconds.
double stream_end(const fs::path& file, const std::string& kind) {
    const auto r = run({"ffprobe", "-v", "error", "-select_streams", kind + ":0", "-show_entries",
                        "packet=pts_time,duration_time", "-of", "csv=p=0", file.string()});
    double end = 0.0;
    std::istringstream lines(r.out);
    std::string line;
    while (std::getline(lines, line)) {
        const auto comma = line.find(',');
        if (comma == std::string::npos || line.starts_with("N/A")) {
            continue;
        }
        const double pts = std::stod(line.substr(0, comma));
        const double dur = line.substr(comma + 1).starts_with("N/A") ? 0.0 : std::stod(line.substr(comma + 1));
        end = std::max(end, pts + dur);
    }
    return end;
}

Measured measure(const fs::path& file) {
    Measured m;
    const auto r =
        run({"ffmpeg", "-hide_banner", "-nostdin", "-i", file.string(), "-af", "ebur128", "-f", "null", "-"});
    const auto pos = r.err.rfind("I:");
    REQUIRE(pos != std::string::npos);
    m.lufs = std::stod(r.err.substr(pos + 2));
    const auto probe =
        run({"ffprobe", "-v", "error", "-print_format", "json", "-show_format", "-show_streams", file.string()});
    const auto j = nlohmann::json::parse(probe.out);
    m.tags = j["format"].value("tags", nlohmann::json::object()).dump();
    for (const auto& s : j["streams"]) {
        m.tags += s.value("tags", nlohmann::json::object()).dump();
        if (s["codec_type"] == "video") {
            m.width = s["width"].get<int>();
            m.height = s["height"].get<int>();
        }
    }
    m.duration = std::stod(j["format"]["duration"].get<std::string>());
    m.video_s = stream_end(file, "v");
    m.audio_s = stream_end(file, "a");
    return m;
}

models::Segment seg(const std::string& id, const std::string& clip, double start, double end) {
    models::Segment s;
    s.id = id;
    s.clip_id = clip;
    s.start_s = start;
    s.end_s = end;
    return s;
}

struct RenderFixture : test::StageFixture {
    ReprocProcessRunner process;
    SystemProbe system;
    bool with_text = magick_available();

    RenderFixture() {
        // A: landscape with speech-like tone and GPS metadata; B: vertical phone clip; C: 4:3 without audio.
        ffmpeg({"-f",
                "lavfi",
                "-i",
                "testsrc2=size=1280x720:rate=30:duration=6",
                "-f",
                "lavfi",
                "-i",
                "sine=frequency=300:sample_rate=48000,volume=0.5",
                "-t",
                "6",
                "-c:v",
                "libx264",
                "-pix_fmt",
                "yuv420p",
                "-c:a",
                "aac",
                "-metadata",
                "location=+06.1234+106.5678/",
                "-metadata",
                "creation_time=2026-07-01T01:00:00Z",
                (footage / "A_lanskap.mp4").string()});
        ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=360x640:rate=30:duration=5", "-f", "lavfi", "-i",
                "sine=frequency=500:sample_rate=48000,volume=0.3", "-t", "5", "-c:v", "libx264", "-pix_fmt", "yuv420p",
                "-c:a", "aac", "-metadata", "creation_time=2026-07-01T01:01:00Z",
                (footage / "B_vertikal.mp4").string()});
        ffmpeg({"-f", "lavfi", "-i", "testsrc=size=640x480:rate=25:duration=4", "-c:v", "libx264", "-pix_fmt",
                "yuv420p", "-metadata", "creation_time=2026-07-01T01:02:00Z",
                (footage / "C_tanpa_suara.mp4").string()});
        // A 12 s "song" in the library.
        fs::create_directories(paths.music_library_dir());
        ffmpeg({"-f", "lavfi", "-i", "sine=frequency=220:sample_rate=44100:duration=12", "-f", "lavfi", "-i",
                "sine=frequency=330:sample_rate=44100:duration=12", "-filter_complex", "amix=inputs=2", "-c:a",
                "libmp3lame", (paths.music_library_dir() / "ceria.mp3").string()});
        models::MusicLibrary library;
        models::MusicTrack ceria;
        ceria.id = "ceria";
        ceria.file = "ceria.mp3";
        ceria.title = "Lagu Ceria";
        ceria.artist = "Artis Contoh";
        ceria.moods = {"santai"};
        ceria.source = models::MusicSource::Other;
        ceria.source_name = "contoh";
        ceria.license = "CC0";
        ceria.source_url = "https://contoh.example/ceria";
        ceria.proof_file = "ceria.lisensi.txt";
        ceria.credit = "Lagu Ceria oleh Artis Contoh";
        library.tracks.push_back(ceria);
        test::write_file(paths.music_library_dir() / "ceria.lisensi.txt", "Lisensi CC0 (contoh fiktif)\n");
        REQUIRE(save_document(paths.music_library_file(), library).has_value());

        test::write_file(paths.data_dir() / "formats" / "uji.yaml",
                         "schema_version: 1\nid: uji\nname: Uji\naspect: \"16:9\"\ntarget_duration_s: 12\n"
                         "min_duration_s: 5\nend_screen_s: 3\nmin_segment_s: 1.5\nmax_footage_use: 1\n"
                         "sections:\n  - {id: hook, title: Hook, share: 0.25}\n"
                         "  - {id: isi, title: Isi, share: 0.5}\n  - {id: penutup, title: Penutup, share: 0.25}\n"
                         "music_moods: [santai]\n");
        test::write_file(paths.glossary_file(), "schema_version: 1\nplaces: [\"Pantai Contohsari\"]\n");
        auto project_doc = load_project(paths, project);
        REQUIRE(project_doc.has_value());
        project_doc->format = "uji";
        project_doc->theme = models::Theme::Beach;
        REQUIRE(save_project(paths, *project_doc).has_value());

        IngestStage ingest(process, system);
        auto c = ctx();
        REQUIRE(ingest.run(c).has_value());
    }

    [[nodiscard]] std::string clip_id(std::string_view prefix) const {
        auto clips = load_document<models::ClipList>(project_dir() / "clips.json");
        REQUIRE(clips.has_value());
        for (const auto& c : clips->clips) {
            if (fs::path(c.source_path).filename().string().starts_with(prefix)) {
                return c.id;
            }
        }
        FAIL("clip not found");
        return "";
    }

    void write_plan() {
        const auto a = clip_id("A_");
        models::Transcript t;
        models::TranscriptSegment s;
        s.start_s = 0.5;
        s.end_s = 2.0;
        s.text = "halo semuanya";
        s.words = {{0.5, 1.0, "halo", 0.9}, {1.1, 2.0, "semuanya", 0.9}};
        t.clips.push_back({a, {s}});
        REQUIRE(save_document(project_dir() / "transcript.json", t).has_value());

        models::EditPlan plan;
        plan.format = "uji";
        plan.target_duration_s = 12.0;
        plan.end_screen_s = 3.0;
        auto labelled = seg("isi-1", a, 2.5, 6.0);
        if (with_text) {
            labelled.location_text = "Pantai Contohsari";
        }
        plan.sections = {{"hook", "Hook", "Pembuka", "santai", {seg("hook-1", a, 0.0, 2.5)}},
                         {"isi", "Isi", "Main", "santai", {labelled, seg("isi-2", clip_id("B_"), 0.0, 3.0)}},
                         {"penutup", "Penutup", "Pulang", "santai", {seg("penutup-1", clip_id("C_"), 0.0, 3.5)}}};
        REQUIRE(save_document(project_dir() / "edit_plan.uji.json", plan).has_value());
    }
};

// Answers thumbnail_text and youtube_metadata like a well-behaved model would.
class PublishLlm final : public ILlmProvider {
public:
    PublishLlm(std::string task, std::vector<LlmRequest>& seen) : task_(std::move(task)), seen_(seen) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        seen_.push_back(request);
        const models::GeneratedBy by{"ollama", "palsu", request.prompt, request.prompt_version};
        if (task_ == "thumbnail_text") {
            return LlmResponse{{{"texts", {"Pantai Contohsari", "Ombaknya Aman?", "Seru Buat Anak Kecil"}}}, by};
        }
        return LlmResponse{{{"titles",
                             {"Pantai Contohsari: Liburan Keluarga <Seru>", "Pantai Contohsari Ramah Anak?",
                              "Main Ombak di Pantai Contohsari"}},
                            {"description", "Kami main ombak dan pasir seharian di Pantai Contohsari."},
                            {"tags", {"Pantai Contohsari", "#pantai", "liburan keluarga", "pantai"}}},
                           by};
    }

private:
    std::string task_;
    std::vector<LlmRequest>& seen_;
};

}  // namespace

// Fase 12 done criterion: the metadata of one video is made through a prompt package pasted
// into Claude, without an API key.
TEST_CASE("YouTube metadata through a pasted Claude answer", "[publish][integration][manual]") {
    RenderFixture f;
    f.write_plan();
    test::write_file(f.paths.glossary_file(),
                     "schema_version: 1\nplaces: [\"Pantai Contohsari\"]\nfamily:\n  - name: Rara\n    role: Kakak\n");
    f.config.llm.premium_provider = "manual";
    f.config.llm.fallback = "ollama:qwen2.5:7b";
    f.config.llm.routing = {{"youtube_metadata", "premium"}};
    auto ctx = f.ctx();
    auto music = MusicStage(f.process).run(ctx);
    INFO((music ? std::string() : music.error().message + "\n" + music.error().detail));
    REQUIRE(music.has_value());
    REQUIRE(RenderStage(f.process, f.system, nullptr, RenderOptions{true, "", false}).run(ctx).has_value());

    test::FakeHttpClient http;  // never called: no local model is asked
    LlmRouter router(f.config, http, ManualContext{&f.paths, f.project});
    MetadataStage metadata([&router](std::string_view task) { return router.for_task(task); });
    auto waiting = metadata.run(ctx);
    REQUIRE_FALSE(waiting.has_value());
    CHECK(waiting.error().code == ErrorCode::AwaitingAnswer);
    const std::string task = "youtube_metadata-uji";
    const auto package = test::read_file(f.project_dir() / "manual" / (task + ".prompt.md"));
    CHECK_THAT(package, ContainsSubstring("0:02 Main (Isi)"));
    CHECK_THAT(package, ContainsSubstring("## Format jawaban"));
    CHECK_FALSE(metadata.is_complete(ctx));

    // What a person copies back from the Claude chat, extra text included.
    const std::string pasted = R"(Tentu, ini judul dan deskripsinya:

```json
{"titles": ["Kakak Main Ombak di Pantai", "Pantai Ramah Anak?", "Seharian di Pantai"],
 "description": "Kakak main ombak dan pasir seharian, lalu kami makan siang di warung dekat pantai.",
 "tags": ["pantai", "liburan keluarga", "main ombak"]}
```

Semoga cocok!)";
    auto saved = save_manual_answer(f.paths, f.project, task, pasted);
    INFO((saved ? std::string() : saved.error().message + "\n" + saved.error().detail));
    REQUIRE(saved.has_value());
    auto made = metadata.run(ctx);
    INFO((made ? std::string() : made.error().message + "\n" + made.error().detail));
    REQUIRE(made.has_value());
    auto meta = load_document<models::YoutubeMetadata>(f.project_dir() / "youtube.json");
    REQUIRE(meta.has_value());
    CHECK(meta->titles[0] == "Rara Main Ombak di Pantai");  // the role became the name again
    CHECK_THAT(meta->description, ContainsSubstring("Rara main ombak"));
    REQUIRE(meta->generated_by.has_value());
    CHECK(meta->generated_by->provider == "manual");
    CHECK(http.posts.empty());
}

TEST_CASE("thumbnails and YouTube metadata from a rendered preview", "[publish][integration]") {
    RenderFixture f;
    f.write_plan();
    auto ctx = f.ctx();
    std::vector<LlmRequest> seen;
    const LlmProviderFactory llm = [&seen](std::string_view task) -> Result<std::unique_ptr<ILlmProvider>> {
        return std::unique_ptr<ILlmProvider>(std::make_unique<PublishLlm>(std::string(task), seen));
    };

    MetadataStage metadata(llm);
    auto too_early = metadata.run(ctx);
    REQUIRE_FALSE(too_early.has_value());
    CHECK_THAT(too_early.error().message, ContainsSubstring("travelcut render trip --preview"));

    REQUIRE(MusicStage(f.process).run(ctx).has_value());
    REQUIRE(RenderStage(f.process, f.system, nullptr, RenderOptions{true, "", false}).run(ctx).has_value());

    REQUIRE_FALSE(metadata.is_complete(ctx));
    auto made = metadata.run(ctx);
    INFO((made ? std::string() : made.error().message + "\n" + made.error().detail));
    REQUIRE(made.has_value());
    CHECK(metadata.is_complete(ctx));
    auto meta = load_document<models::YoutubeMetadata>(f.project_dir() / "youtube.json");
    REQUIRE(meta.has_value());
    CHECK(meta->titles[0] == "Pantai Contohsari: Liburan Keluarga (Seru)");
    CHECK(meta->tags == std::vector<std::string>{"pantai contohsari", "pantai", "liburan keluarga"});
    // An 11.5 s video has no chapter of 10 s or more besides the merged one: no chapter list.
    CHECK(meta->chapters.empty());
    CHECK_THAT(meta->warnings.back(), ContainsSubstring("render preview"));
    CHECK_THAT(meta->description, ContainsSubstring("Musik:\n- Lagu Ceria oleh Artis Contoh\n"));
    CHECK(meta->description.find('<') == std::string::npos);
    CHECK(meta->generated_by->prompt == "youtube_metadata");
    const auto& prompt = seen.back().user;
    CHECK_THAT(prompt, ContainsSubstring("Pantai Contohsari"));
    CHECK_THAT(prompt, ContainsSubstring("0:02 Main (Isi)"));  // chapter times from the render
    const auto txt = test::read_file(f.project_dir() / "youtube.txt");
    CHECK_THAT(txt, ContainsSubstring("PILIHAN JUDUL\n1. Pantai Contohsari"));

    if (!f.with_text) {
        SKIP("ImageMagick 7 (magick) tidak terpasang");
    }
    ThumbnailStage thumbnail(f.process, llm);
    REQUIRE_FALSE(thumbnail.is_complete(ctx));
    auto thumbs = thumbnail.run(ctx);
    INFO((thumbs ? std::string() : thumbs.error().message + "\n" + thumbs.error().detail));
    REQUIRE(thumbs.has_value());
    CHECK(thumbnail.is_complete(ctx));
    auto set = load_document<models::ThumbnailSet>(f.project_dir() / "thumbnails.json");
    REQUIRE(set->items.size() == 3);
    CHECK(set->items[0].text == "PANTAI CONTOHSARI");
    CHECK(set->items[2].text == "SERU BUAT ANAK KECIL");
    CHECK(set->items[1].layout == "kiri_atas");
    CHECK(set->warnings.empty());
    for (const auto& t : set->items) {
        const auto r = run({"magick", "identify", "-format", "%w %h %m", (f.project_dir() / t.file).string()});
        CHECK(r.out == "1280 720 JPEG");
    }
    CHECK_FALSE(fs::exists(f.project_dir() / "tmp" / "thumb-frame-1.png"));

    // The finished preview passes the quality check: no red findings.
    auto render_info = load_document<models::RenderInfo>(f.project_dir() / "render.uji.preview.json");
    CHECK(render_info->end_screen_s == 3.0);
    REQUIRE(render_info->overlays.size() == 1);
    CHECK(render_info->overlays[0].text == "Pantai Contohsari");
    CHECK(render_info->overlays[0].lines == 1);
    // Regression: the PNG size was read with OpenCV, which is built without PNG support here.
    CHECK(render_info->overlays[0].height > 10);
    CHECK(render_info->overlays[0].width > 50);
    CHECK(render_info->overlays[0].y + render_info->overlays[0].height == 310);  // bottom at 86% of 360
    CHECK(std::abs(render_info->overlays[0].from_s - 2.5) < 0.01);               // 0.5 s into the segment at 2.0 s
    for (const auto& t : set->items) {
        REQUIRE(t.text_box.has_value());
        CHECK(t.text_box->width > 200);
    }
    QualityStage check(f.process, QualityOptions{true, ""});
    REQUIRE_FALSE(check.is_complete(ctx));
    auto checked = check.run(ctx);
    INFO((checked ? std::string() : checked.error().message + "\n" + checked.error().detail));
    REQUIRE(checked.has_value());
    CHECK(check.is_complete(ctx));
    auto report = load_document<models::QualityReport>(f.project_dir() / "quality_report.json");
    REQUIRE(report.has_value());
    INFO(quality_report_text(*report, false));
    CHECK(count_findings(report->findings).red == 0);
    CHECK(report->preview);
    for (const auto& finding : report->findings) {
        if (finding.rule == "thumbnail.terbaca") {
            CHECK(finding.level != models::FindingLevel::Red);
        }
    }

    // A changed plan makes both stages run again.
    auto plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.uji.json");
    plan->sections[0].chapter_title = "Halo";
    REQUIRE(save_document(f.project_dir() / "edit_plan.uji.json", *plan).has_value());
    CHECK_FALSE(thumbnail.is_complete(ctx));
    CHECK_FALSE(metadata.is_complete(ctx));
}

TEST_CASE("preview render: music, cross-fades, -14 LUFS, no metadata", "[render][integration]") {
    RenderFixture f;
    f.write_plan();
    auto ctx = f.ctx();

    MusicStage music(f.process);
    REQUIRE_FALSE(music.is_complete(ctx));
    auto picked = music.run(ctx);
    INFO((picked ? std::string() : picked.error().message + "\n" + picked.error().detail));
    REQUIRE(picked.has_value());
    REQUIRE(music.is_complete(ctx));
    auto music_doc = load_document<models::MusicPlan>(f.project_dir() / "music.json");
    REQUIRE(music_doc->cues.size() == 3);
    CHECK(music_doc->cues[1].track_id == "ceria");
    CHECK(music_doc->cues[1].start_offset_s > 2.0);  // the song plays on into the next section

    RenderStage render(f.process, f.system, nullptr, RenderOptions{true, "", false});
    REQUIRE_FALSE(render.is_complete(ctx));
    auto result = render.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    CHECK(render.is_complete(ctx));
    CHECK_FALSE(f.progress.empty());
    CHECK(f.progress.back().percent == 100.0);

    const auto output = f.project_dir() / "output" / "trip.uji.preview.mp4";
    REQUIRE(fs::exists(output));
    const auto m = measure(output);
    CHECK(m.width == 640);
    CHECK(m.height == 360);
    CHECK(m.lufs > -15.5);
    CHECK(m.lufs < -12.5);
    CHECK(m.tags.find("location") == std::string::npos);
    CHECK(m.tags.find("106.5678") == std::string::npos);
    CHECK(m.tags.find("creation_time") == std::string::npos);

    auto info = load_document<models::RenderInfo>(f.project_dir() / "render.uji.preview.json");
    REQUIRE(info.has_value());
    // 2.5 + 6.5 + 3.5 seconds minus two 0.5 s cross-fades.
    CHECK(std::abs(info->sections.back().end_s - 11.5) < 0.01);
    CHECK(std::abs(m.duration - 11.5) < 0.25);
    // Regression: the blurred end-screen background once cut the sound off after 5 s.
    CHECK(std::abs(m.video_s - 11.5) < 0.1);
    CHECK(std::abs(m.audio_s - m.video_s) < 0.1);
    CHECK(info->sections[1].start_s == 2.0);
    CHECK(info->encoder == "libx264");
    REQUIRE(info->loudness.has_value());
    CHECK(std::abs(info->loudness->integrated_lufs + 14.0) < 1.5);
    REQUIRE(info->subtitles.has_value());
    const auto srt = test::read_file(f.project_dir() / *info->subtitles);
    CHECK_THAT(srt, ContainsSubstring("halo semuanya"));
    CHECK_THAT(srt, ContainsSubstring("00:00:00,500 -->"));

    // Segments are kept and reused; the big intermediate files are removed.
    const auto temp = f.project_dir() / "render" / "uji-preview";
    CHECK_FALSE(fs::exists(temp / "timeline.mkv"));
    std::size_t segments = 0;
    for (const auto& e : fs::directory_iterator(temp)) {
        segments += e.path().filename().string().starts_with("seg-") ? 1 : 0;
    }
    CHECK(segments == 4);

    // An edited plan makes music and render incomplete again; unchanged segments are reused.
    auto plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.uji.json");
    plan->sections[2].chapter_title = "Sampai jumpa";
    REQUIRE(save_document(f.project_dir() / "edit_plan.uji.json", *plan).has_value());
    CHECK_FALSE(music.is_complete(ctx));
    REQUIRE(music.run(ctx).has_value());
    CHECK_FALSE(render.is_complete(ctx));
    const auto first_segment_time = fs::last_write_time(fs::directory_iterator(temp)->path());
    REQUIRE(render.run(ctx).has_value());
    CHECK((fs::last_write_time(fs::directory_iterator(temp)->path()) == first_segment_time));
}

namespace {

// Sees one person on the right of every frame.
class RightSidePerson final : public IPersonDetector {
public:
    explicit RightSidePerson(int& calls) : calls_(calls) {}
    Result<std::vector<PersonBox>> detect(const cv::Mat& /*frame*/) override {
        ++calls_;
        return std::vector<PersonBox>{{0.75, 0.2, 0.1, 0.6, 0.9}};
    }

private:
    int& calls_;
};

}  // namespace

TEST_CASE("vertical render follows people in wide clips and shows the cost card", "[render][integration][crop]") {
    RenderFixture f;
    test::write_file(f.paths.data_dir() / "formats" / "uji_vertikal.yaml",
                     "schema_version: 1\nid: uji_vertikal\nname: Uji Vertikal\naspect: \"9:16\"\n"
                     "wide_clips: ikuti_orang\ntarget_duration_s: 12\nmin_duration_s: 5\nend_screen_s: 0\n"
                     "min_segment_s: 1\nmax_footage_use: 1\ncards: {biaya: isi}\n"
                     "sections:\n  - {id: hook, title: Hook, share: 0.25}\n"
                     "  - {id: isi, title: Isi, share: 0.5}\n  - {id: penutup, title: Penutup, share: 0.25}\n"
                     "music_moods: [santai]\n");
    auto project = load_project(f.paths, f.project);
    project->format = "uji_vertikal";
    REQUIRE(save_project(f.paths, *project).has_value());
    models::Costs costs;
    costs.items = {{models::CostCategory::Ticket, "Tiket", 40000, 4}};
    REQUIRE(save_document(f.project_dir() / "costs.json", costs).has_value());

    const auto a = f.clip_id("A_");
    models::EditPlan plan;
    plan.format = "uji_vertikal";
    plan.target_duration_s = 12.0;
    plan.end_screen_s = 0.0;
    plan.sections = {{"hook", "Hook", "Pembuka", "santai", {seg("hook-1", f.clip_id("C_"), 0.0, 3.0)}},
                     {"isi", "Isi", "Main", "santai", {seg("isi-1", a, 0.0, 6.0)}},
                     {"penutup", "Penutup", "Pulang", "santai", {seg("penutup-1", f.clip_id("B_"), 0.0, 3.0)}}};
    REQUIRE(save_document(f.project_dir() / "edit_plan.uji_vertikal.json", plan).has_value());
    auto ctx = f.ctx();
    REQUIRE(MusicStage(f.process).run(ctx).has_value());

    int calls = 0;
    RenderStage render(f.process, f.system, nullptr, RenderOptions{true, "", false},
                       [&calls]() -> Result<std::unique_ptr<IPersonDetector>> {
                           return std::unique_ptr<IPersonDetector>(std::make_unique<RightSidePerson>(calls));
                       });
    auto result = render.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    CHECK(calls >= 15);  // 3 s + 6 s of wide footage at 2 frames a second; the vertical clip is not cropped
    const auto output = f.project_dir() / "output" / "trip.uji_vertikal.preview.mp4";
    REQUIRE(fs::exists(output));
    const auto m = measure(output);
    CHECK(m.width == 360);
    CHECK(m.height == 640);
    auto info = load_document<models::RenderInfo>(f.project_dir() / "render.uji_vertikal.preview.json");
    REQUIRE(info.has_value());
    if (f.with_text) {
        const auto card = std::ranges::find_if(info->overlays, [](const auto& o) { return o.kind == "kartu_biaya"; });
        REQUIRE(card != info->overlays.end());
        CHECK(card->from_s >= 3.0);  // over the isi segment
        CHECK(card->x >= 0);
        CHECK(card->x + card->width <= 360);
    }
    // A second render reuses the detected path without asking the detector again.
    const int before = calls;
    auto plan2 = load_document<models::EditPlan>(f.project_dir() / "edit_plan.uji_vertikal.json");
    plan2->sections[2].chapter_title = "Sampai jumpa";
    REQUIRE(save_document(f.project_dir() / "edit_plan.uji_vertikal.json", *plan2).has_value());
    REQUIRE(MusicStage(f.process).run(ctx).has_value());
    REQUIRE(render.run(ctx).has_value());
    CHECK(calls == before * 2);  // detection runs per render, frames are cached on disk

    // Without the model the clip is cropped in the middle, with a warning.
    RenderStage no_model(f.process, f.system, nullptr, RenderOptions{true, "", false},
                         []() -> Result<std::unique_ptr<IPersonDetector>> {
                             return make_error(ErrorCode::NotFound, "Model deteksi orang belum ada.");
                         });
    ctx.fresh = true;
    REQUIRE(no_model.run(ctx).has_value());
    auto info2 = load_document<models::RenderInfo>(f.project_dir() / "render.uji_vertikal.preview.json");
    REQUIRE(info2.has_value());
    CHECK(std::ranges::any_of(info2->warnings,
                              [](const std::string& w) { return w.find("Model deteksi") != std::string::npos; }));
}

// Fase 9 done criterion: one trip gives the guide video and three Shorts.
TEST_CASE("one trip renders the main video and three Shorts", "[render][integration][shorts]") {
    RenderFixture f;
    // Eight more 10 s clips so the Shorts have enough different footage.
    for (int i = 1; i <= 8; ++i) {
        ffmpeg({"-f", "lavfi", "-i", std::format("testsrc2=size=640x360:rate=30:duration=10"), "-f", "lavfi", "-i",
                std::format("sine=frequency={}:sample_rate=48000,volume=0.3", 200 + 50 * i), "-t", "10", "-c:v",
                "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-metadata",
                std::format("creation_time=2026-07-01T02:{:02}:00Z", i),
                (f.footage / std::format("D{}.mp4", i)).string()});
    }
    {
        auto c = f.ctx();
        c.fresh = true;
        REQUIRE(IngestStage(f.process, f.system).run(c).has_value());
    }
    f.write_plan();  // the main format ("uji")
    auto project = load_project(f.paths, f.project);
    project->extra_formats = {"shorts"};
    REQUIRE(save_project(f.paths, *project).has_value());

    auto ctx = f.ctx();
    ShortsPlanStage plan(
        [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
            return make_error(ErrorCode::Network, "tidak dipakai");
        },
        "shorts", false);
    auto planned = plan.run(ctx);
    INFO((planned ? std::string() : planned.error().message + "\n" + planned.error().detail));
    REQUIRE(planned.has_value());

    auto outputs = select_outputs(f.paths, f.project, "");
    REQUIRE(outputs.has_value());
    REQUIRE(outputs->size() == 4);
    for (const auto& o : *outputs) {
        INFO(o.id);
        auto music = MusicStage(f.process, o.id).run(ctx);
        INFO((music ? std::string() : music.error().message + "\n" + music.error().detail));
        REQUIRE(music.has_value());
        RenderStage render(f.process, f.system, nullptr, RenderOptions{true, o.id, false},
                           []() -> Result<std::unique_ptr<IPersonDetector>> {
                               return make_error(ErrorCode::NotFound, "Model deteksi orang belum ada.");
                           });
        auto done = render.run(ctx);
        INFO((done ? std::string() : done.error().message + "\n" + done.error().detail));
        REQUIRE(done.has_value());
        const auto file = f.project_dir() / "output" / ("trip." + o.id + ".preview.mp4");
        REQUIRE(fs::exists(file));
        const auto m = measure(file);
        if (o.format == "shorts") {
            CHECK(m.width == 360);
            CHECK(m.height == 640);
            CHECK(m.duration <= 60.5);
            CHECK(m.duration >= 15.0);
        } else {
            CHECK(m.width == 640);
        }
    }
    CHECK(fs::exists(f.project_dir() / "music.shorts-3.json"));
    CHECK(fs::exists(f.project_dir() / "render.shorts-1.preview.json"));
}

TEST_CASE("render without songs and with burned subtitles", "[render][integration]") {
    RenderFixture f;
    f.write_plan();
    fs::remove(f.paths.music_library_file());
    auto ctx = f.ctx();
    MusicStage music(f.process);
    REQUIRE(music.run(ctx).has_value());
    auto music_doc = load_document<models::MusicPlan>(f.project_dir() / "music.json");
    CHECK(music_doc->cues.empty());
    REQUIRE(music_doc->warnings.size() == 1);
    CHECK_THAT(music_doc->warnings[0], ContainsSubstring("tanpa musik"));

    RenderStage render(f.process, f.system, nullptr, RenderOptions{true, "", true});
    auto result = render.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    auto info = load_document<models::RenderInfo>(f.project_dir() / "render.uji.preview.json");
    CHECK(info->subtitles_burned);
    CHECK_FALSE(info->warnings.empty());
    const auto m = measure(f.project_dir() / "output" / "trip.uji.preview.mp4");
    CHECK(std::abs(m.lufs + 14.0) < 1.5);
}

TEST_CASE("songs without a complete license are never used", "[render][integration][music]") {
    RenderFixture f;
    f.write_plan();
    auto ctx = f.ctx();
    REQUIRE(MusicStage(f.process).run(ctx).has_value());  // licensed: picked
    CHECK_FALSE(load_document<models::MusicPlan>(f.project_dir() / "music.json")->cues.empty());

    // The proof disappears after the song was picked: render plays that section without music.
    fs::remove(f.paths.music_library_dir() / "ceria.lisensi.txt");
    RenderStage render(f.process, f.system, nullptr, RenderOptions{true, "", false});
    REQUIRE(render.run(ctx).has_value());
    auto info = load_document<models::RenderInfo>(f.project_dir() / "render.uji.preview.json");
    REQUIRE_FALSE(info->warnings.empty());
    CHECK_THAT(info->warnings.front(), ContainsSubstring("Lisensi lagu \"Lagu Ceria\" belum lengkap"));

    // A new music choice leaves the song out and says why.
    auto again = MusicStage(f.process).run(ctx);
    REQUIRE(again.has_value());
    auto music = load_document<models::MusicPlan>(f.project_dir() / "music.json");
    CHECK(music->cues.empty());
    REQUIRE(music->warnings.size() == 2);
    CHECK_THAT(music->warnings[1], ContainsSubstring("1 lagu di Bank Musik belum dipakai"));
}

TEST_CASE("render refuses an invalid plan and a full disk", "[render][integration]") {
    RenderFixture f;
    f.write_plan();
    auto ctx = f.ctx();
    REQUIRE(MusicStage(f.process).run(ctx).has_value());

    struct FullDisk final : ISystemProbe {
        [[nodiscard]] std::optional<std::uint64_t> total_ram_bytes() const override { return std::nullopt; }
        [[nodiscard]] std::optional<std::uint64_t> free_disk_bytes(const fs::path& /*p*/) const override {
            return 1000;
        }
    } full;
    RenderStage render(f.process, full, nullptr, RenderOptions{true, "", false});
    auto no_space = render.run(ctx);
    REQUIRE_FALSE(no_space.has_value());
    CHECK_THAT(no_space.error().message, ContainsSubstring("Ruang disk tidak cukup"));

    auto plan = load_document<models::EditPlan>(f.project_dir() / "edit_plan.uji.json");
    plan->sections.pop_back();
    REQUIRE(save_document(f.project_dir() / "edit_plan.uji.json", *plan).has_value());
    auto invalid = render.run(ctx);
    REQUIRE_FALSE(invalid.has_value());
    CHECK_THAT(invalid.error().message, ContainsSubstring("travelcut plan-edit trip"));
    auto music_again = MusicStage(f.process).run(ctx);
    REQUIRE_FALSE(music_again.has_value());
}

namespace {

struct Violation {
    std::string name;
    std::vector<std::string> video_filter;  // extra ffmpeg arguments for the synthetic video
    std::string rule;
    models::FindingLevel level;
};

}  // namespace

TEST_CASE("quality check finds each broken rule in synthetic videos", "[quality][integration]") {
    RenderFixture f;
    f.write_plan();
    auto ctx = f.ctx();
    const auto output = f.project_dir() / "output" / "trip.uji.preview.mp4";
    fs::create_directories(output.parent_path());
    const auto make_video = [&](const std::string& video_graph, const std::string& audio_graph,
                                const std::vector<std::string>& extra) {
        std::vector<std::string> args = {"-f",
                                         "lavfi",
                                         "-i",
                                         "testsrc2=size=640x360:rate=30:duration=10",
                                         "-f",
                                         "lavfi",
                                         "-i",
                                         "sine=frequency=440:sample_rate=48000:duration=10",
                                         "-filter_complex",
                                         video_graph + ";" + audio_graph,
                                         "-map",
                                         "[v]",
                                         "-map",
                                         "[a]",
                                         "-c:v",
                                         "libx264",
                                         "-preset",
                                         "ultrafast",
                                         "-pix_fmt",
                                         "yuv420p",
                                         "-c:a",
                                         "aac",
                                         "-map_metadata",
                                         "-1"};
        args.insert(args.end(), extra.begin(), extra.end());
        args.push_back(output.string());
        ffmpeg(args);
    };
    const std::string video = "[0:v]null[v]";
    const std::string audio = "[1:a]loudnorm=I=-14:TP=-2:LRA=11[a]";
    const auto write_render = [&] {
        models::RenderInfo info;
        info.format = "uji";
        info.preview = true;
        info.output = "output/trip.uji.preview.mp4";
        info.duration_s = 10.0;
        info.width = 640;
        info.height = 360;
        info.fps = 30;
        info.rendered_at = now_iso8601_utc() + std::to_string(std::rand());  // NOLINT: a new render each time
        info.end_screen_s = 3.0;
        info.sections = {{"hook", "Pembuka", 0, 3}, {"isi", "Main", 3, 7}, {"penutup", "Pulang", 7, 10}};
        REQUIRE(save_document(f.project_dir() / "render.uji.preview.json", info).has_value());
        return info;
    };
    const auto check = [&]() {
        QualityStage stage(f.process, QualityOptions{true, ""});
        auto ran = stage.run(ctx);
        INFO((ran ? std::string() : ran.error().message + "\n" + ran.error().detail));
        REQUIRE(ran.has_value());
        auto report = load_document<models::QualityReport>(f.project_dir() / "quality_report.json");
        REQUIRE(report.has_value());
        return *report;
    };
    const auto has = [](const models::QualityReport& r, std::string_view rule, models::FindingLevel level) {
        return std::ranges::any_of(r.findings, [&](const auto& x) { return x.rule == rule && x.level == level; });
    };

    QualityStage missing(f.process, QualityOptions{true, ""});
    auto none = missing.run(ctx);
    REQUIRE_FALSE(none.has_value());
    CHECK_THAT(none.error().message, ContainsSubstring("travelcut render trip --preview"));

    // The clean synthetic video: nothing red in sound, picture or privacy.
    make_video(video, audio, {});
    write_render();
    auto clean = check();
    INFO(quality_report_text(clean, false));
    CHECK(count_findings(clean.findings).red == 0);
    CHECK(has(clean, "audio.loudness", models::FindingLevel::Green));
    CHECK(has(clean, "gambar.beku", models::FindingLevel::Green));

    const std::vector<Violation> violations = {
        {"terlalu pelan",
         {"[0:v]null[v]", "[1:a]loudnorm=I=-14:TP=-2:LRA=11,volume=-12dB[a]"},
         "audio.loudness",
         models::FindingLevel::Red},
        {"gambar hitam",
         {"[0:v]drawbox=enable='between(t,4,6)':color=black:t=fill[v]", audio},
         "gambar.hitam",
         models::FindingLevel::Red},
        {"gambar beku",
         {"[0:v]split[x][y];[x][y]freezeframes=first=30:last=240:replace=30[v]", audio},
         "gambar.beku",
         models::FindingLevel::Red},
        {"hening",
         {video, "[1:a]loudnorm=I=-14:TP=-2:LRA=11,volume=enable='between(t,2,8)':volume=0[a]"},
         "audio.hening",
         models::FindingLevel::Red}};
    for (const auto& v : violations) {
        INFO(v.name);
        make_video(v.video_filter[0], v.video_filter[1], {});
        write_render();
        const auto report = check();
        INFO(quality_report_text(report, false));
        CHECK(has(report, v.rule, v.level));
    }

    // GPS left in the file.
    make_video(video, audio, {"-metadata", "location=+06.1234+106.5678/"});
    write_render();
    CHECK(has(check(), "privasi.gps", models::FindingLevel::Red));

    // Text outside the safe area, broken chapters, a song without licence: from the project files.
    make_video(video, audio, {});
    auto info = write_render();
    info.overlays = {{"teks_lokasi", "Pantai Contohsari", 1.0, 4.0, 30, 330, 300, 28, 1}};
    REQUIRE(save_document(f.project_dir() / "render.uji.preview.json", info).has_value());
    models::YoutubeMetadata yt;
    yt.format = "uji";
    yt.titles = {"Pantai Contohsari bersama keluarga", "B Pantai", "C Pantai"};
    yt.chapters = {{1, "Awal"}, {3, "Main"}};
    REQUIRE(save_document(f.project_dir() / "youtube.json", yt).has_value());
    models::MusicPlan music;
    music.cues = {{"isi", "tanpa-lisensi", 0, -18, -10}};
    REQUIRE(save_document(f.project_dir() / "music.json", music).has_value());
    const auto report = check();
    INFO(quality_report_text(report, false));
    CHECK(has(report, "teks.area_aman", models::FindingLevel::Red));
    CHECK(has(report, "chapter.awal", models::FindingLevel::Red));
    CHECK(has(report, "chapter.jumlah", models::FindingLevel::Red));
    CHECK(has(report, "hak.lisensi_musik", models::FindingLevel::Red));  // not in the Bank Musik
    CHECK(has(report, "privasi.blur", models::FindingLevel::NotApplicable));

    // The report stays current until the render or one of the files it read changes.
    CHECK(quality_report_current(f.paths, "trip", "uji", true));
    CHECK(QualityStage(f.process, QualityOptions{true, ""}).is_complete(ctx));
    CHECK_FALSE(quality_report_current(f.paths, "trip", "uji", false));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    yt.titles[0] = "Judul baru";
    REQUIRE(save_document(f.project_dir() / "youtube.json", yt).has_value());
    CHECK_FALSE(quality_report_current(f.paths, "trip", "uji", true));
    check();
    CHECK(quality_report_current(f.paths, "trip", "uji", true));
    write_render();
    CHECK_FALSE(quality_report_current(f.paths, "trip", "uji", true));
}

// ---------------------------------------------------------------- Fase 13: narration, colour, brand

namespace {

// Mean volume (dB) of `length` seconds from `start` in a file, optionally through a band-pass.
double mean_volume(const fs::path& file, double start, double length, const std::string& band = "") {
    const std::string af = (band.empty() ? "" : band + ",") + "volumedetect";
    // Seeking on the output side and audio only: exact, whatever the interleaving of the file.
    const auto r = run({"ffmpeg", "-hide_banner", "-nostdin", "-i", file.string(), "-vn", "-af",
                        std::format("atrim=start={}:duration={},{}", start, length, af), "-f", "null", "-"});
    const auto pos = r.err.rfind("mean_volume:");
    INFO("filter: " << af << " pada " << start << " dtk\n" << r.err);
    REQUIRE(pos != std::string::npos);
    return std::stod(r.err.substr(pos + 12));
}

double integrated_lufs(const fs::path& file) {
    const auto r =
        run({"ffmpeg", "-hide_banner", "-nostdin", "-i", file.string(), "-af", "ebur128", "-f", "null", "-"});
    const auto pos = r.err.rfind("I:");
    REQUIRE(pos != std::string::npos);
    return std::stod(r.err.substr(pos + 2));
}

// 1 s of hiss, 2 s of a "voice" (two tones) over the same hiss, 1 s of hiss.
void noisy_recording(const fs::path& out) {
    ffmpeg({"-f", "lavfi", "-i", "anoisesrc=color=white:amplitude=0.03:sample_rate=48000:duration=4", "-f", "lavfi",
            "-i", "sine=frequency=220:sample_rate=48000:duration=2", "-f", "lavfi", "-i",
            "sine=frequency=660:sample_rate=48000:duration=2", "-filter_complex",
            "[1][2]amix=inputs=2,volume=0.6,adelay=1000|1000,apad=whole_dur=4[v];[0][v]amix=inputs=2:normalize=0",
            "-c:a", "aac", "-b:a", "192k", out.string()});
}

}  // namespace

TEST_CASE("narration: noise filter and level on synthetic audio", "[narration][integration]") {
    test::StageFixture f;
    ReprocProcessRunner process;
    const auto raw = f.dir.path() / "rekaman.m4a";
    noisy_recording(raw);
    const double raw_snr = mean_volume(raw, 1.2, 1.6) - mean_volume(raw, 0.1, 0.8);

    const auto bytes = test::read_file(raw);
    auto plain = add_narration(f.paths, f.config, process, f.project,
                               {models::NarrationSlot::Intro, "", models::NoiseFilter::None, "m4a"}, bytes);
    INFO((plain ? std::string() : plain.error().message + "\n" + plain.error().detail));
    REQUIRE(plain.has_value());
    auto cleaned = add_narration(f.paths, f.config, process, f.project,
                                 {models::NarrationSlot::Intro, "", models::NoiseFilter::Afftdn, "m4a"}, bytes);
    REQUIRE(cleaned.has_value());
    CHECK(cleaned->id == "intro-2");
    // No speech in the (absent) clips: the recording goes to the fallback level.
    CHECK(cleaned->target_lufs == Catch::Approx(kNarrationFallbackLufs));
    CHECK(cleaned->duration_s == Catch::Approx(4.0).margin(0.1));

    const auto plain_wav = f.project_dir() / plain->processed_file;
    const auto clean_wav = f.project_dir() / cleaned->processed_file;
    CHECK(std::abs(integrated_lufs(clean_wav) - kNarrationFallbackLufs) < 1.5);
    CHECK(std::abs(integrated_lufs(plain_wav) - kNarrationFallbackLufs) < 1.5);
    const double plain_snr = mean_volume(plain_wav, 1.2, 1.6) - mean_volume(plain_wav, 0.1, 0.8);
    const double clean_snr = mean_volume(clean_wav, 1.2, 1.6) - mean_volume(clean_wav, 0.1, 0.8);
    INFO("SNR mentah " << raw_snr << " dB, tanpa filter " << plain_snr << " dB, afftdn " << clean_snr << " dB");
    CHECK(std::abs(plain_snr - raw_snr) < 3.0);  // the high-pass alone barely touches white hiss
    CHECK(clean_snr > plain_snr + 6.0);          // the noise floor drops under the voice

    // The rumble under 80 Hz is cut in every mode.
    const auto rumble = f.dir.path() / "dengung.wav";
    ffmpeg({"-f", "lavfi", "-i", "sine=frequency=40:sample_rate=48000:duration=3", "-f", "lavfi", "-i",
            "sine=frequency=440:sample_rate=48000:duration=3", "-filter_complex", "amix=inputs=2", rumble.string()});
    auto hum =
        add_narration(f.paths, f.config, process, f.project,
                      {models::NarrationSlot::Closing, "", models::NoiseFilter::None, "wav"}, test::read_file(rumble));
    REQUIRE(hum.has_value());
    // Compared with the 440 Hz tone, since the level of the whole recording changes too.
    const auto low_band = "lowpass=f=60,lowpass=f=60";
    const auto mid_band = "bandpass=f=440:width_type=q:w=4";
    const auto hum_wav = f.project_dir() / hum->processed_file;
    const double before = mean_volume(rumble, 0.5, 2.0, low_band) - mean_volume(rumble, 0.5, 2.0, mid_band);
    const double after = mean_volume(hum_wav, 0.5, 2.0, low_band) - mean_volume(hum_wav, 0.5, 2.0, mid_band);
    INFO("40 Hz dibanding 440 Hz: sebelum " << before << " dB, sesudah " << after << " dB");
    CHECK(after < before - 10.0);
}

TEST_CASE("camera colour matching on a test image through ffmpeg", "[color][integration]") {
    const test::TempDir dir;
    const auto reference = dir.path() / "kamera-a.png";
    const auto cast = dir.path() / "kamera-b.png";
    const auto fixed = dir.path() / "kamera-b-koreksi.png";
    ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=320x180", "-frames:v", "1", reference.string()});
    // Camera B: warmer, flatter and darker than A.
    ffmpeg({"-i", reference.string(), "-vf", "colorchannelmixer=rr=0.9:gg=0.8:bb=0.65,eq=contrast=0.85:brightness=0.03",
            "-frames:v", "1", cast.string()});
    const auto png_to_jpg = [&](const fs::path& png) {
        const auto jpg = fs::path(png).replace_extension(".jpg");
        ffmpeg({"-i", png.string(), "-q:v", "2", jpg.string()});
        return jpg;
    };
    const auto a = image_color_stats(cv::imread(png_to_jpg(reference).string()));
    const auto b = image_color_stats(cv::imread(png_to_jpg(cast).string()));
    models::DeviceColor device;
    color_correction(b, a, device);
    const auto filter = color_fix_filter(device);
    REQUIRE_FALSE(filter.empty());
    ffmpeg({"-i", cast.string(), "-vf", filter, "-frames:v", "1", fixed.string()});
    const auto after = image_color_stats(cv::imread(png_to_jpg(fixed).string()));
    double before_gap = 0.0;
    double after_gap = 0.0;
    for (std::size_t c = 0; c < 3; ++c) {
        before_gap += std::abs(b.mean[c] - a.mean[c]) + std::abs(b.stddev[c] - a.stddev[c]);
        after_gap += std::abs(after.mean[c] - a.mean[c]) + std::abs(after.stddev[c] - a.stddev[c]);
    }
    INFO("selisih sebelum " << before_gap << ", sesudah " << after_gap);
    CHECK(after_gap < before_gap / 4.0);
    // The preview (OpenCV) and the render (ffmpeg) apply the same correction.
    const auto preview = image_color_stats(apply_color_fix(cv::imread(png_to_jpg(cast).string()), device));
    for (std::size_t c = 0; c < 3; ++c) {
        CHECK(std::abs(preview.mean[c] - after.mean[c]) < 3.0);
    }
}

// Fase 13 done criterion: a video with a voiceover and footage of two cameras looks the same
// throughout and carries the channel's logo and font.
TEST_CASE("render with narration, two cameras, logo and brand font", "[render][integration][brand]") {
    RenderFixture f;
    f.write_plan();
    auto ctx = f.ctx();

    // Two cameras: A and C from the "phone", B from the "action cam" with a warm cast.
    auto clips = load_document<models::ClipList>(f.project_dir() / "clips.json");
    REQUIRE(clips.has_value());
    models::SceneList scenes;
    fs::create_directories(f.project_dir() / "keyframes");
    for (auto& c : clips->clips) {
        const bool action_cam = fs::path(c.source_path).filename().string().starts_with("B_");
        c.device = action_cam ? "Kamera Aksi" : "Ponsel";
        const auto rel = "keyframes/" + c.id + ".jpg";
        ffmpeg({"-ss", "1", "-i", c.source_path, "-frames:v", "1", "-vf",
                action_cam ? "colorchannelmixer=rr=1.0:gg=0.85:bb=0.7" : "null", "-q:v", "2",
                (f.project_dir() / rel).string()});
        models::Scene s;
        s.id = c.id + "-1";
        s.clip_id = c.id;
        s.end_s = c.duration_s;
        s.keyframes = {{1.0, rel, 100.0, false}};
        scenes.scenes.push_back(s);
    }
    REQUIRE(save_document(f.project_dir() / "clips.json", *clips).has_value());
    REQUIRE(save_document(f.project_dir() / "scenes.json", scenes).has_value());

    // Brand: logo, and DejaVu Sans Bold (Bitstream Vera licence) as the text font when present.
    const auto brand = f.paths.brand_dir();
    fs::create_directories(brand / "fonts");
    ffmpeg({"-f", "lavfi", "-i", "color=c=0xFF6F00:size=240x120", "-frames:v", "1", (brand / "logo.png").string()});
    const fs::path dejavu = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf";
    const bool own_font = f.with_text && fs::exists(dejavu);
    if (own_font) {
        fs::copy_file(dejavu, brand / "fonts" / "DejaVuSans-Bold.ttf");
        test::write_file(brand / "fonts" / "LICENSE.txt", "Bitstream Vera Fonts Copyright ... (lisensi bebas)\n");
        auto style = test::read_file(f.paths.style_file());
        const auto at = style.find("body: \"\"");
        REQUIRE(at != std::string::npos);
        style.replace(at, 8, "body: \"DejaVuSans-Bold.ttf\"");
        test::write_file(f.paths.style_file(), style);
    }

    // A 2 s voiceover (1 kHz) placed in the middle section.
    const auto voice = f.dir.path() / "narasi.wav";
    ffmpeg({"-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=48000:duration=2", voice.string()});
    auto take = add_narration(f.paths, f.config, f.process, f.project,
                              {models::NarrationSlot::Intro, "sambutan", models::NoiseFilter::Afftdn, "wav"},
                              test::read_file(voice));
    INFO((take ? std::string() : take.error().message + "\n" + take.error().detail));
    REQUIRE(take.has_value());
    auto placed =
        place_narration_take(f.paths, f.project, take->id, {"", std::string("isi"), 0, std::nullopt, std::nullopt});
    INFO((placed ? std::string() : placed.error().message));
    REQUIRE(placed.has_value());
    for (const auto& issue : placed->issues) {
        INFO(issue.message);
    }
    CHECK(placed->issues.empty());

    MusicStage music(f.process);
    REQUIRE(music.run(ctx).has_value());
    RenderStage render(f.process, f.system, nullptr, RenderOptions{true, "", false});
    auto result = render.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());

    auto match = load_document<models::ColorMatch>(f.project_dir() / "color_match.json");
    REQUIRE(match.has_value());
    CHECK(match->reference_device == "Ponsel");
    CHECK(color_match_active(*match));
    CHECK_FALSE(color_fix_filter(*device_color(*match, "Kamera Aksi")).empty());

    auto info = load_document<models::RenderInfo>(f.project_dir() / "render.uji.preview.json");
    REQUIRE(info.has_value());
    if (own_font) {
        CHECK(info->warnings.empty());
    }
    const auto logo = std::ranges::find_if(info->overlays, [](const auto& o) { return o.kind == "logo"; });
    REQUIRE(logo != info->overlays.end());
    CHECK(logo->from_s == Catch::Approx(info->sections[1].start_s));
    CHECK(logo->to_s - logo->from_s <= 3.0);
    const auto voiced = std::ranges::find_if(info->segments, [](const auto& s) { return s.id == "narasi-intro-1"; });
    REQUIRE(voiced != info->segments.end());

    // The voice is heard over the clip under it; the 1 kHz band is quiet elsewhere.
    const auto output = f.project_dir() / "output" / "trip.uji.preview.mp4";
    const auto m = measure(output);
    CHECK(std::abs(m.audio_s - m.video_s) < 0.1);
    CHECK(m.lufs > -15.5);
    CHECK(m.lufs < -12.5);
    const auto band = "bandpass=f=1000:width_type=q:w=8,bandpass=f=1000:width_type=q:w=8";
    INFO("narasi " << voiced->start_s << "-" << voiced->end_s << " dtk; bagian akhir mulai "
                   << info->sections.back().start_s << "; durasi " << info->duration_s);
    const double in_voice = mean_volume(output, voiced->start_s + 0.3, 1.2, band);
    const double outside = mean_volume(output, info->sections.back().start_s + 0.5, 1.5, band);
    INFO("1 kHz saat narasi " << in_voice << " dB, di luar " << outside << " dB");
    CHECK(in_voice > outside + 15.0);

    // The logo shows in the top right corner after the hook (orange pixels), not during the hook.
    const auto frame_at = [&](double t) {
        const auto jpg = f.dir.path() / std::format("frame-{:.1f}.jpg", t);
        ffmpeg({"-ss", std::format("{:.2f}", t), "-i", output.string(), "-frames:v", "1", jpg.string()});
        return cv::imread(jpg.string());
    };
    const auto corner_is_orange = [](const cv::Mat& img) {
        const auto px = img.at<cv::Vec3b>(img.rows / 20 + 4, img.cols - img.cols / 20 - 8);
        return px[2] > 200 && px[1] > 80 && px[1] < 160 && px[0] < 60;
    };
    CHECK(corner_is_orange(frame_at(logo->from_s + 1.0)));
    CHECK_FALSE(corner_is_orange(frame_at(0.5)));

    // travelcut check: the logo rule is green.
    QualityStage check(f.process, QualityOptions{true, ""});
    auto checked = check.run(ctx);
    INFO((checked ? std::string() : checked.error().message + "\n" + checked.error().detail));
    REQUIRE(checked.has_value());
    auto report = load_document<models::QualityReport>(f.project_dir() / "quality_report.json");
    REQUIRE(report.has_value());
    const auto logo_rule = std::ranges::find_if(report->findings, [](const auto& x) { return x.rule == "hook.logo"; });
    REQUIRE(logo_rule != report->findings.end());
    CHECK(logo_rule->level == models::FindingLevel::Green);
}
