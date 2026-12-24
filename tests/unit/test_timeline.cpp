#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/Hash.hpp"
#include "core/Timeline.hpp"

using namespace tc;
using Catch::Approx;

namespace {

models::Segment seg(const std::string& id, const std::string& clip, double start, double end) {
    models::Segment s;
    s.id = id;
    s.clip_id = clip;
    s.start_s = start;
    s.end_s = end;
    return s;
}

models::EditPlan plan() {
    models::EditPlan p;
    p.sections = {{"hook", "Hook", "Pembuka", "santai", {seg("h1", "a", 10.0, 14.0)}},
                  {"isi", "Isi", "Main", "santai", {seg("i1", "b", 0.0, 6.0), seg("i2", "a", 20.0, 24.0)}},
                  {"penutup", "Penutup", "Pulang", "santai", {seg("p1", "c", 0.0, 8.0)}}};
    return p;
}

}  // namespace

TEST_CASE("sections overlap by the cross-fade; segments inside are hard cuts", "[timeline]") {
    const auto t = make_timeline(plan(), 0.5);
    CHECK(t.transition_s == 0.5);
    REQUIRE(t.sections.size() == 3);
    CHECK(t.sections[0].start_s == 0.0);
    CHECK(t.sections[0].chapter_title == "Pembuka");
    CHECK(t.sections[1].start_s == Approx(3.5));
    CHECK(t.sections[1].end_s == Approx(13.5));
    CHECK(t.sections[2].start_s == Approx(13.0));
    CHECK(t.duration_s == Approx(21.0));
    REQUIRE(t.segments.size() == 4);
    CHECK(t.segments[2].id == "i2");
    CHECK(t.segments[2].start_s == Approx(9.5));

    CHECK(make_timeline(plan(), 10.0).transition_s == Approx(1.0));  // at most a quarter of the shortest section
    CHECK(make_timeline(plan(), 0.0).duration_s == Approx(22.0));
    models::EditPlan one;
    one.sections = {plan().sections[0]};
    CHECK(make_timeline(one, 0.5).transition_s == 0.0);
    CHECK(make_timeline(models::EditPlan{}, 0.5).duration_s == 0.0);
}

TEST_CASE("subtitles follow the speech into the rendered timeline", "[timeline][subtitles]") {
    models::Transcript tr;
    models::TranscriptSegment inside;  // clip a 11–13: inside h1 (10–14)
    inside.start_s = 11.0;
    inside.end_s = 13.0;
    inside.text = "ayo ke pantai";
    inside.words = {{11.0, 11.4, "ayo", 0.9}, {11.5, 11.8, "ke", 0.9}, {12.0, 13.0, "pantai", 0.9}};
    models::TranscriptSegment cut;  // clip a 23–26: only "wah" (23–23.5) lies inside i2 (20–24)
    cut.start_s = 23.0;
    cut.end_s = 26.0;
    cut.text = "wah dingin sekali";
    cut.words = {{23.0, 23.5, "wah", 0.9}, {24.2, 25.0, "dingin", 0.9}, {25.1, 26.0, "sekali", 0.9}};
    models::TranscriptSegment no_words;  // clip c 2–4, no word times, fully inside p1
    no_words.start_s = 2.0;
    no_words.end_s = 4.0;
    no_words.text = "sampai jumpa";
    models::TranscriptSegment outside = no_words;  // clip c 7–9: crosses the end of p1
    outside.start_s = 7.0;
    outside.end_s = 9.0;
    tr.clips = {{"a", {inside, cut}}, {"c", {no_words, outside}}};

    const auto t = make_timeline(plan(), 0.5);
    const auto cues = timeline_cues(plan(), t, tr, SubtitleOptions{});
    REQUIRE(cues.size() == 3);
    CHECK(cues[0].text == "ayo ke pantai");
    CHECK(cues[0].start_s == Approx(1.0));
    CHECK(cues[1].text == "wah");
    CHECK(cues[1].start_s == Approx(12.5));  // i2 starts at 9.5 in the video, word at 3 s into it
    CHECK(cues[2].text == "sampai jumpa");
    CHECK(cues[2].start_s == Approx(15.0));
}

TEST_CASE("fingerprints are stable and sensitive", "[timeline]") {
    CHECK(fingerprint("") == "cbf29ce484222325");
    CHECK(fingerprint("a") == fingerprint("a"));
    CHECK(fingerprint("a") != fingerprint("b"));
    CHECK(fingerprint("abc").size() == 16);
}
