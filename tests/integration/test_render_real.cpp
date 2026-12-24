// Music choice and render with the real ffmpeg on synthetic clips (preview size, so it is quick).

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "services/FFmpeg.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"
#include "stages/IngestStage.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PublishStages.hpp"
#include "stages/RenderStage.hpp"
#include "support/StageFixture.hpp"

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
};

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
        library.tracks.push_back({"ceria",
                                  "ceria.mp3",
                                  "Lagu Ceria",
                                  "Artis Contoh",
                                  {"santai"},
                                  std::nullopt,
                                  0.0,
                                  "contoh",
                                  "CC0",
                                  "Lagu Ceria oleh Artis Contoh"});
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
    CHECK(fs::last_write_time(fs::directory_iterator(temp)->path()) == first_segment_time);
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
