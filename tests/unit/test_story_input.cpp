#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/StoryInput.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

models::ClipList two_clips() {
    models::ClipList clips;
    models::Clip a;
    a.id = "a";
    a.duration_s = 20.0;
    models::Clip b = a;
    b.id = "b";
    b.duration_s = 8.0;
    clips.clips = {a, b};
    return clips;
}

models::Scene scene(const std::string& clip, double start, double end, double score, bool major = false) {
    models::Scene s;
    s.clip_id = clip;
    s.start_s = start;
    s.end_s = end;
    s.description = "Anak bermain di " + clip;
    s.category = models::ShotCategory::Reaction;
    s.scores = models::SceneScores{score, score, score};
    if (major) {
        s.issues = {{models::IssueType::Blurry, models::IssueSeverity::Major, 1.0, ""}};
    }
    return s;
}

models::Transcript transcript() {
    models::Transcript t;
    models::TranscriptSegment s;
    s.start_s = 1.0;
    s.end_s = 2.0;
    s.text = "wah \"keren\"";
    s.words = {{1.0, 1.4, "wah", 0.9}, {1.5, 2.0, "\"keren\"", 0.9}};
    t.clips.push_back(models::ClipTranscript{"a", {s}});
    return t;
}

}  // namespace

TEST_CASE("moments come from scenes and highlights in clip order", "[plan][moments]") {
    const auto clips = two_clips();
    models::SceneList scenes;
    scenes.scenes = {scene("a", 0.0, 10.0, 8), scene("a", 10.0, 20.0, 5, true)};  // clip b not analysed
    models::ClipSummaryList summaries;
    summaries.clips.push_back(models::ClipSummary{"a", "ringkas", "spot", {{0.5, 3.0, "tawa anak"}, {25, 30, "x"}}});
    const auto t = transcript();
    const auto moments = build_moments(clips, &scenes, &t, &summaries);
    REQUIRE(moments.size() == 4);
    CHECK(moments[0].id == "m1");
    CHECK(moments[0].clip_id == "a");
    CHECK(moments[0].speech == "wah 'keren'");
    CHECK(moments[1].category == "sorotan");  // highlight 0.5–3 sorted after scene 0–10
    CHECK(moments[2].problems == "blur");
    CHECK(moments[3].clip_id == "b");  // whole clip, no scenes
    CHECK(moments[3].end_s == 8.0);
    const auto text = moments_text(moments);
    CHECK_THAT(text, ContainsSubstring("m1 | a | 0.0–10.0 | reaksi | 8/8/8 | Anak bermain di a | \"wah 'keren'\" | -"));
    CHECK_THAT(text, ContainsSubstring("| blur"));

    const auto top = build_moments(clips, &scenes, &t, &summaries, 2);
    REQUIRE(top.size() == 2);
    CHECK(top[0].id == "m1");
    CHECK(top[1].id == "m2");
}

TEST_CASE("usable footage leaves out scenes with major problems", "[plan][moments]") {
    const auto clips = two_clips();
    models::SceneList scenes;
    scenes.scenes = {scene("a", 0.0, 10.0, 8), scene("a", 10.0, 20.0, 5, true)};
    CHECK(usable_footage_s(clips, &scenes) == 18.0);  // 10 s of a + all 8 s of b
    CHECK(usable_footage_s(clips, nullptr) == 28.0);
}

TEST_CASE("prompt texts for sections, summaries and speech", "[plan][moments]") {
    VideoFormat f;
    f.id = "uji";
    f.end_screen_s = 20.0;
    f.sections = {{"hook", "Hook", 0.5, false, "pembuka"}, {"penutup", "Penutup", 0.5, true, "akhir"}};
    const auto sections = sections_text(f, 100.0);
    CHECK_THAT(sections, ContainsSubstring("1. hook (wajib) ~50 dtk: Hook — pembuka"));
    CHECK_THAT(sections, ContainsSubstring("2. penutup (opsional) ~50 dtk"));

    models::ClipSummaryList summaries;
    summaries.clips.push_back(models::ClipSummary{"a", "Anak main pasir.", "spot", {}});
    CHECK(summaries_text(summaries, two_clips()) == "a (20 dtk, cocok untuk spot): Anak main pasir.\n");
    CHECK(summaries_text({}, two_clips()) == "(belum ada ringkasan)\n");

    const auto t = transcript();
    CHECK(speech_lines(&t, "a") == "[1.0–2.0] wah \"keren\"\n");
    CHECK(speech_lines(&t, "b") == "(tidak ada ucapan)\n");
    CHECK(speech_between(&t, "a", 0.0, 1.45, 100) == "wah");
    CHECK(speech_between(nullptr, "a", 0.0, 10.0, 100).empty());
}

TEST_CASE("an answer becomes an edit plan; unknown moments are reported", "[plan][moments]") {
    VideoFormat f;
    f.id = "uji";
    f.end_screen_s = 20.0;
    f.sections = {{"hook", "Hook", 1.0, false, ""}};
    std::vector<Moment> moments(1);
    moments[0].id = "m1";
    moments[0].clip_id = "klip-panjang-1234";
    const nlohmann::json answer = {
        {"sections",
         {{{"id", "hook"},
           {"chapter_title", "Pembuka"},
           {"music_mood", "santai"},
           {"moments",
            {{{"moment", "m1"}, {"start_s", 1.0}, {"end_s", 4.0}, {"reason", "lucu"}, {"location_text", "X"}},
             {{"moment", "m9"}, {"start_s", 0.0}, {"end_s", 2.0}, {"reason", "?"}}}}}}}};
    const auto draft = plan_from_answer(answer, moments, f, 90.0);
    REQUIRE(draft.plan.sections.size() == 1);
    const auto& section = draft.plan.sections[0];
    CHECK(section.title == "Hook");
    REQUIRE(section.segments.size() == 1);
    CHECK(section.segments[0].id == "hook-1");
    CHECK(section.segments[0].clip_id == "klip-panjang-1234");
    CHECK(section.segments[0].location_text == "X");
    CHECK(draft.plan.target_duration_s == 90.0);
    REQUIRE(draft.issues.size() == 1);
    CHECK_THAT(draft.issues[0].message, ContainsSubstring("\"m9\""));
}
