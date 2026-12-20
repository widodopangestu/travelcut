#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/ThumbnailPicker.hpp"
#include "core/YoutubeText.hpp"
#include "services/Magick.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

models::RenderInfo render(std::vector<std::pair<double, double>> spans) {
    models::RenderInfo r;
    int i = 0;
    for (const auto& [a, b] : spans) {
        r.sections.push_back({"s" + std::to_string(++i), "Bab " + std::to_string(i), a, b});
        r.duration_s = b;
    }
    return r;
}

models::Segment seg(const std::string& clip, double a, double b) {
    models::Segment s;
    s.clip_id = clip;
    s.start_s = a;
    s.end_s = b;
    return s;
}

models::Scene scene(const std::string& clip, double a, double b, double score, std::vector<double> keys,
                    bool blurry = false) {
    models::Scene s;
    s.clip_id = clip;
    s.start_s = a;
    s.end_s = b;
    s.scores = models::SceneScores{score, score, score};
    for (const double k : keys) {
        s.keyframes.push_back({k, "", 100.0, blurry});
    }
    return s;
}

}  // namespace

TEST_CASE("chapter timestamps in YouTube's format", "[metadata]") {
    CHECK(chapter_timestamp(0.0) == "0:00");
    CHECK(chapter_timestamp(65.9) == "1:05");
    CHECK(chapter_timestamp(725.0) == "12:05");
    CHECK(chapter_timestamp(3723.0) == "1:02:03");
    CHECK(chapter_timestamp(-1.0) == "0:00");
}

TEST_CASE("chapters start at 0:00, short ones are merged, fewer than 3 are dropped", "[metadata]") {
    auto ok = make_chapters(render({{0, 30}, {29.5, 90.2}, {89.7, 150}}));
    REQUIRE(ok.chapters.size() == 3);
    CHECK(ok.chapters[0].time_s == 0.0);
    CHECK(ok.chapters[1].time_s == 29.0);
    CHECK(ok.chapters[2].title == "Bab 3");
    CHECK(ok.warnings.empty());

    auto merged = make_chapters(render({{0, 5}, {4.5, 60}, {59.5, 64}, {63.5, 120}, {119.5, 180}}));
    REQUIRE(merged.chapters.size() == 3);
    CHECK(merged.chapters[0].title == "Bab 2");  // the 5 s hook joins the next chapter
    CHECK(merged.chapters[0].time_s == 0.0);
    CHECK(merged.chapters[1].title == "Bab 4");
    CHECK(merged.warnings.size() == 2);

    auto few = make_chapters(render({{0, 30}, {29.5, 60}}));
    CHECK(few.chapters.empty());
    CHECK_THAT(few.warnings.back(), ContainsSubstring("minimal 3"));
}

TEST_CASE("music credits, safe text and tags", "[metadata]") {
    models::MusicLibrary lib;
    models::MusicTrack a;
    a.id = "a";
    a.file = "a.mp3";
    a.title = "Ombak Pagi";
    a.artist = "Artis Contoh";
    a.source = models::MusicSource::Pixabay;
    a.license = "Pixabay License";
    models::MusicTrack b;
    b.id = "b";
    b.file = "b.mp3";
    b.title = "Lagu B";
    b.credit = "Lagu B oleh <Seseorang>";
    lib.tracks = {a, b};
    models::MusicPlan plan;
    plan.cues = {
        {"hook", "a", 0, -18, -10}, {"isi", "a", 30, -18, -10}, {"x", "b", 0, -18, -10}, {"y", "hilang", 0, -18, -10}};
    CHECK(music_credits(plan, lib) ==
          "- Ombak Pagi – Artis Contoh (Pixabay, Pixabay License)\n- Lagu B oleh (Seseorang)\n");

    CHECK(youtube_safe("a <b> c") == "a (b) c");
    const auto tags = clean_tags({"#Pantai", "pantai", "  Liburan Keluarga ", "a,b", ""});
    CHECK(tags == std::vector<std::string>{"pantai", "liburan keluarga", "ab"});
    std::vector<std::string> many(100, "");
    for (std::size_t i = 0; i < many.size(); ++i) {
        many[i] = "tag panjang nomor " + std::to_string(i);
    }
    std::size_t total = 0;
    for (const auto& t : clean_tags(many)) {
        total += t.size() + 1;
    }
    CHECK(total <= kMaxTagsChars + 1);
}

TEST_CASE("the description and youtube.txt are assembled by the program", "[metadata]") {
    const std::vector<models::Chapter> chapters = {{0, "Pembuka"}, {30, "Main ombak"}, {95, "Pulang"}};
    const auto d = assemble_description("Liburan ke pantai.\n\n", chapters, "- Lagu A\n", "Keluarga Contoh");
    CHECK(d ==
          "Liburan ke pantai.\n\nBab:\n0:00 Pembuka\n0:30 Main ombak\n1:35 Pulang\n\nMusik:\n- Lagu A\n"
          "\nTerima kasih sudah menonton Keluarga Contoh! Subscribe untuk ide liburan keluarga berikutnya.\n");
    CHECK(assemble_description("Teks", {}, "", "") == "Teks");
    CHECK(assemble_description(std::string(6000, 'x'), {}, "", "").size() == kMaxDescriptionChars);

    models::YoutubeMetadata meta;
    meta.titles = {"Pantai Contohsari – Seru!", "Judul 2"};
    meta.description = "Deskripsi";
    meta.tags = {"pantai", "liburan"};
    meta.warnings = {"Catatan"};
    const auto txt = youtube_text_file(meta);
    CHECK_THAT(txt, ContainsSubstring("1. Pantai Contohsari – Seru! (25 karakter)"));
    CHECK_THAT(txt, ContainsSubstring("TAG\npantai, liburan\n"));
    CHECK_THAT(txt, ContainsSubstring("CATATAN\n- Catatan"));
}

TEST_CASE("thumbnail frames: best scores, different sections, no blurry or broken footage", "[thumbnail]") {
    models::EditPlan plan;
    plan.sections = {{"hook", "Hook", "", "", {seg("a", 0, 10)}},
                     {"spot", "Spot", "", "", {seg("b", 0, 20), seg("a", 20, 30)}},
                     {"penutup", "Penutup", "", "", {seg("c", 0, 10)}}};
    models::SceneList scenes;
    scenes.scenes = {scene("a", 0, 10, 9, {2.0, 2.5}),    // best, hook
                     scene("a", 20, 30, 8, {25.0}),       // spot, same clip a
                     scene("b", 0, 20, 7, {5.0}),         // spot, clip b
                     scene("b", 0, 20, 10, {6.0}, true),  // blurry: skipped
                     scene("a", 40, 50, 10, {45.0})};     // not in the plan
    auto broken = scene("c", 0, 10, 10, {3.0});
    broken.issues = {{models::IssueType::Shaky, models::IssueSeverity::Major, 3.0, ""}};
    scenes.scenes.push_back(broken);
    const auto frames = pick_thumbnail_frames(plan, &scenes);
    REQUIRE(frames.size() == 3);
    CHECK(frames[0].clip_id == "a");
    CHECK(frames[0].time_s == 2.0);
    CHECK(frames[1].clip_id == "b");  // another section and clip
    CHECK(frames[2].clip_id == "c");  // midpoint fallback: its only scene is broken
    CHECK(frames[2].time_s == 5.0);
    CHECK(frames[2].score == 0.0);

    const auto without_scenes = pick_thumbnail_frames(plan, nullptr);
    REQUIRE(without_scenes.size() == 3);
    CHECK(without_scenes[0].time_s == 5.0);
}

TEST_CASE("thumbnail text helpers", "[thumbnail]") {
    CHECK(utf8_length("Pantai – Seru") == 13);
    CHECK(upper_ascii("Pantai Rahasia é!") == "PANTAI RAHASIA é!");
    CHECK(limit_words("satu dua tiga empat lima", 4) == "satu dua tiga empat");
    CHECK(limit_words("  satu   dua ", 4) == "satu dua");
}

TEST_CASE("thumbnail magick arguments match the golden files", "[thumbnail][golden]") {
    const ToolsConfig tools;
    const ThumbnailStyle style{"DejaVu-Sans-Bold", "#FFFFFF", "#FFC107", "#1E88E5", {}};
    for (const auto layout : {ThumbnailLayout::BottomLeft, ThumbnailLayout::TopLeft, ThumbnailLayout::RightBox}) {
        const auto args = thumbnail_args(tools, "/work/p/tmp/thumb-frame-1.png", "PANTAI 100% SERU", layout, style,
                                         "/work/p/output/p.thumb-1.jpg");
        const auto diff = test::golden_mismatch("thumbnail_" + layout_name(layout), args);
        INFO(diff);
        CHECK(diff.empty());
    }
    auto branded = style;
    branded.font = "/data/brand/fonts/Nunito/Nunito-Black.ttf";
    branded.logo = "/data/brand/logo.png";
    const auto diff = test::golden_mismatch(
        "thumbnail_brand_logo", thumbnail_args(tools, "/work/p/tmp/thumb-frame-1.png", "PANTAI 100% SERU",
                                               ThumbnailLayout::TopLeft, branded, "/work/p/output/p.thumb-1.jpg"));
    INFO(diff);
    CHECK(diff.empty());
    const auto no_font = thumbnail_args(tools, "/f.png", "X", ThumbnailLayout::TopLeft, ThumbnailStyle{}, "/o.jpg");
    CHECK(std::ranges::find(no_font, "-font") == no_font.end());
}
