#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/PlanValidator.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

VideoFormat small_format() {
    VideoFormat f;
    f.id = "uji";
    f.name = "Uji";
    f.target_duration_s = 100.0;
    f.min_duration_s = 10.0;
    f.end_screen_s = 20.0;
    f.min_segment_s = 1.5;
    f.sections = {{"hook", "Hook", 0.2, false, ""},
                  {"isi", "Isi", 0.5, false, ""},
                  {"kuliner", "Kuliner", 0.1, true, ""},
                  {"penutup", "Penutup", 0.2, false, ""}};
    f.music_moods = {"santai", "hangat_keluarga"};
    return f;
}

models::Clip clip(const std::string& id, double duration) {
    models::Clip c;
    c.id = id;
    c.duration_s = duration;
    return c;
}

models::Segment seg(const std::string& clip_id, double start, double end) {
    models::Segment s;
    s.clip_id = clip_id;
    s.start_s = start;
    s.end_s = end;
    return s;
}

struct Fixture {
    VideoFormat format = small_format();
    PlanContext ctx;

    Fixture() {
        models::ClipList clips;
        clips.clips = {clip("a", 60.0), clip("b", 60.0), clip("c", 60.0)};
        models::Transcript t;
        models::TranscriptSegment sentence;
        sentence.start_s = 10.0;
        sentence.end_s = 14.0;
        sentence.text = "wah ombaknya besar sekali";
        t.clips.push_back(models::ClipTranscript{"a", {sentence}});
        models::SceneList scenes;
        models::Scene bad;
        bad.clip_id = "c";
        bad.start_s = 50.0;
        bad.end_s = 60.0;
        bad.issues = {{models::IssueType::Shaky, models::IssueSeverity::Major, 3.0, ""}};
        scenes.scenes = {bad};
        ctx = make_plan_context(format, 100.0, clips, &t, &scenes, {"Pantai Contohsari"});
    }

    // 20 + 50 + 30 (kuliner absent: targets become 20/50/30 scaled... see section_targets)
    [[nodiscard]] models::EditPlan valid_plan() const {
        models::EditPlan plan;
        plan.format = "uji";
        plan.target_duration_s = 100.0;
        models::PlanSection hook{"hook", "Hook", "Pembuka", "santai", {seg("a", 0.0, 10.0), seg("b", 0.0, 12.5)}};
        models::PlanSection isi{
            "isi", "Isi", "Main di pantai", "hangat_keluarga", {seg("a", 14.0, 40.0), seg("b", 20.0, 51.25)}};
        models::PlanSection penutup{"penutup", "Penutup", "Pulang", "santai", {seg("c", 0.0, 25.0)}};
        plan.sections = {hook, isi, penutup};
        int n = 0;
        for (auto& s : plan.sections) {
            for (auto& x : s.segments) {
                x.id = "s" + std::to_string(++n);
            }
        }
        return plan;
    }
};

bool mentions(const std::vector<PlanIssue>& issues, const std::string& text) {
    return std::ranges::any_of(issues, [&](const PlanIssue& i) { return i.message.find(text) != std::string::npos; });
}

}  // namespace

TEST_CASE("section targets renormalise over present sections and keep the end screen", "[plan][validator]") {
    Fixture f;
    const auto plan = f.valid_plan();
    const auto targets = section_targets(f.ctx, plan);
    REQUIRE(targets.size() == 3);
    CHECK(targets.at("hook") == Approx(100.0 * 0.2 / 0.9));
    CHECK(targets.at("isi") == Approx(100.0 * 0.5 / 0.9));
    CHECK(targets.at("penutup") == Approx(100.0 * 0.2 / 0.9));

    f.ctx.target_s = 50.0;  // penutup would get 11 s: raised to the 20 s end screen
    const auto short_targets = section_targets(f.ctx, plan);
    CHECK(short_targets.at("penutup") == Approx(20.0));
    CHECK(short_targets.at("hook") + short_targets.at("isi") == Approx(30.0));
}

TEST_CASE("a plan that follows every rule is valid", "[plan][validator]") {
    Fixture f;
    const auto issues = validate_plan(f.valid_plan(), f.ctx);
    INFO(describe_issues(issues));
    CHECK_FALSE(has_errors(issues));
    CHECK(plan_duration(f.valid_plan()) == Approx(104.75));
}

TEST_CASE("validator reports each broken rule in Indonesian", "[plan][validator]") {
    Fixture f;
    auto plan = f.valid_plan();
    auto& hook = plan.sections[0].segments;
    hook[0].end_s = 12.0;                  // cuts the sentence 10–14
    hook.push_back(seg("a", 41.0, 42.0));  // shorter than 1.5 s
    hook.back().id = "s99";
    hook.push_back(seg("x", 0.0, 3.0));                         // unknown clip
    hook.push_back(seg("b", 55.0, 70.0));                       // past the clip end
    plan.sections[1].segments.push_back(seg("a", 20.0, 30.0));  // footage used twice
    plan.sections[1].segments.back().location_text = "Pantai Karangan";
    plan.sections[0].music_mood = "disko";
    const auto issues = validate_plan(plan, f.ctx);
    INFO(describe_issues(issues));
    CHECK(mentions(issues, "memotong kalimat di detik 12.0"));
    CHECK(mentions(issues, "lebih pendek dari 1.5 detik"));
    CHECK(mentions(issues, "klip \"x\" tidak ada"));
    CHECK(mentions(issues, "di luar durasi klip"));
    CHECK(mentions(issues, "sudah dipakai di"));
    CHECK(mentions(issues, "teks lokasi \"Pantai Karangan\" tidak ada di catatan"));
    CHECK(mentions(issues, "Mood musik \"disko\""));
    CHECK(mentions(issues, "Bagian \"hook\" berdurasi"));
    CHECK(mentions(issues, "Total durasi"));
}

TEST_CASE("validator checks sections, order, end screen and known places", "[plan][validator]") {
    Fixture f;
    auto plan = f.valid_plan();
    plan.sections[1].segments.back().location_text = "pantai contohsari";  // case-insensitive match
    CHECK_FALSE(has_errors(validate_plan(plan, f.ctx)));

    auto missing = f.valid_plan();
    missing.sections.erase(missing.sections.begin() + 1);
    CHECK(mentions(validate_plan(missing, f.ctx), "Bagian wajib \"isi\""));

    auto swapped = f.valid_plan();
    std::swap(swapped.sections[0], swapped.sections[1]);
    CHECK(mentions(validate_plan(swapped, f.ctx), "ikuti urutan"));

    auto unknown = f.valid_plan();
    unknown.sections[1].id = "pantai";
    CHECK(mentions(validate_plan(unknown, f.ctx), "tidak ada di format uji"));

    auto twice = f.valid_plan();
    twice.sections.insert(twice.sections.begin() + 1, twice.sections[0]);
    CHECK(mentions(validate_plan(twice, f.ctx), "lebih dari sekali"));

    auto no_closing = f.valid_plan();
    no_closing.sections.pop_back();
    CHECK(mentions(validate_plan(no_closing, f.ctx), "Bagian terakhir harus \"penutup\""));

    auto short_closing = f.valid_plan();
    short_closing.sections.back().segments[0].end_s = 15.0;
    CHECK(mentions(validate_plan(short_closing, f.ctx), "minimal 20.0 detik untuk end screen"));

    auto narration = f.valid_plan();
    auto& voiced = narration.sections[1].segments[0];
    voiced.kind = models::SegmentKind::Narration;
    voiced.narration_id = "intro-1";
    CHECK(mentions(validate_plan(narration, f.ctx), "tidak ada di narration.json"));
    auto with_take = f.ctx;
    with_take.narrations["intro-1"] = voiced.end_s - voiced.start_s;
    CHECK(validate_plan(narration, with_take).empty());
    with_take.narrations["intro-1"] = voiced.end_s - voiced.start_s + 2.0;
    CHECK(mentions(validate_plan(narration, with_take), "tempatkan ulang narasinya"));

    auto duplicate_id = f.valid_plan();
    duplicate_id.sections[1].segments[0].id = "s1";
    CHECK(mentions(validate_plan(duplicate_id, f.ctx), "dipakai dua kali"));

    models::EditPlan empty;
    CHECK(mentions(validate_plan(empty, f.ctx), "tidak punya bagian"));
}

TEST_CASE("footage with major quality problems is only a warning", "[plan][validator]") {
    Fixture f;
    auto plan = f.valid_plan();
    plan.sections.back().segments[0] = seg("c", 35.0, 58.0);
    plan.sections.back().segments[0].id = "s9";
    const auto issues = validate_plan(plan, f.ctx);
    CHECK(mentions(issues, "footage bermasalah (goyang)"));
    CHECK_FALSE(has_errors(issues));
    CHECK_THAT(describe_issues(issues), ContainsSubstring("(peringatan)"));
}

TEST_CASE("cut points avoid sentences", "[plan][tidy]") {
    Fixture f;
    CHECK(cut_point(f.ctx, "a", 5.0, 0) == 5.0);
    CHECK(cut_point(f.ctx, "a", 11.0, 0) == 10.0);
    CHECK(cut_point(f.ctx, "a", 13.0, 0) == 14.0);
    CHECK(cut_point(f.ctx, "a", 13.0, -1) == 10.0);
    CHECK(cut_point(f.ctx, "a", 11.0, +1) == 14.0);
    CHECK(cut_point(f.ctx, "a", 10.1, 0) == 10.1);  // within tolerance of the edge
    CHECK(cut_point(f.ctx, "b", 11.0, 0) == 11.0);  // no speech in clip b
}

TEST_CASE("tidy moves cuts out of sentences and clamps to the clip", "[plan][tidy]") {
    Fixture f;
    auto plan = f.valid_plan();
    plan.sections[0].segments[0] = seg("a", -2.0, 12.5);  // ends mid-sentence -> 14
    plan.sections[2].segments[0] = seg("c", 30.0, 75.0);  // past the end -> 60
    tidy_plan(plan, f.ctx);
    CHECK(plan.sections[0].segments[0].start_s == 0.0);
    const double end = plan.sections[0].segments[0].end_s;
    CHECK((end <= 10.0 || end >= 14.0));  // never inside the sentence 10–14
    CHECK(plan.sections[2].segments[0].end_s <= 60.0);
}

TEST_CASE("tidy snaps a mid-sentence end to the sentence end when lengths allow", "[plan][tidy]") {
    Fixture f;
    auto plan = f.valid_plan();
    plan.sections[0].segments[0] = seg("a", 0.0, 12.5);  // hook 25 s: within the band, no shrinking
    plan.sections[0].segments[1].end_s = 10.0;           // 14 + 10 = 24 s, inside the band
    tidy_plan(plan, f.ctx);
    CHECK(plan.sections[0].segments[0].end_s == 14.0);
}

TEST_CASE("tidy shortens and lengthens sections toward their targets", "[plan][tidy]") {
    Fixture f;
    auto plan = f.valid_plan();
    plan.sections[1].segments[1].end_s = 59.0;  // isi far too long (~65 s vs 55.6)
    plan.sections[0].segments[1].end_s = 4.0;   // hook too short (~14 s vs 22.2)
    REQUIRE(has_errors(validate_plan(plan, f.ctx)));
    tidy_plan(plan, f.ctx);
    const auto issues = validate_plan(plan, f.ctx);
    INFO(describe_issues(issues));
    CHECK_FALSE(has_errors(issues));
    // Lengthening never runs into another use of the same clip (b 20–... is used by isi).
    CHECK(plan.sections[0].segments[1].end_s <= 20.0);
}

// Regression: a real trip video jumped three times because the AI picked two pieces of one clip
// with only a few seconds left out between them.
TEST_CASE("neighbouring pieces of one clip are joined into one shot", "[plan][tidy]") {
    Fixture f;
    const auto plan_with = [&](std::vector<models::Segment> segments) {
        auto plan = f.valid_plan();
        plan.sections[1].segments = std::move(segments);
        return plan;
    };

    auto plan = plan_with({seg("b", 20.0, 25.0), seg("b", 29.0, 34.0), seg("b", 36.0, 38.0), seg("a", 14.0, 30.0)});
    plan.sections[1].segments[1].location_text = "Pantai Contohsari";
    CHECK(mentions(validate_plan(plan, f.ctx), "gambar akan melompat"));
    CHECK(join_jump_cuts(plan, f.ctx) == 2);
    const auto& joined = plan.sections[1].segments;
    REQUIRE(joined.size() == 2);
    CHECK(joined[0].start_s == 20.0);
    CHECK(joined[0].end_s == 38.0);
    CHECK(joined[0].location_text == "Pantai Contohsari");
    CHECK_FALSE(mentions(validate_plan(plan, f.ctx), "gambar akan melompat"));

    const auto kept = [&](std::vector<models::Segment> segments) {
        auto p = plan_with(std::move(segments));
        return join_jump_cuts(p, f.ctx) == 0;
    };
    CHECK(kept({seg("b", 20.0, 25.0), seg("a", 14.0, 20.0), seg("b", 29.0, 34.0)}));  // another clip in between
    CHECK(kept({seg("b", 20.0, 25.0), seg("b", 40.0, 45.0)}));                        // far apart: another moment
    CHECK(kept({seg("b", 20.0, 35.0), seg("b", 38.0, 45.0)}));                        // would be too long
    CHECK(kept({seg("b", 29.0, 34.0), seg("b", 20.0, 25.0)}));                        // backwards
    CHECK(kept({seg("b", 10.0, 11.0), seg("b", 14.0, 18.0)}));                        // the hook uses 0-12.5
    CHECK(kept({seg("c", 44.0, 49.0), seg("c", 53.0, 58.0)}));                        // shaky from 50 on

    auto places = plan_with({seg("b", 20.0, 25.0), seg("b", 29.0, 34.0)});
    places.sections[1].segments[0].location_text = "Pantai Contohsari";
    places.sections[1].segments[1].location_text = "Bukit Contoh";
    CHECK(join_jump_cuts(places, f.ctx) == 0);
    auto narration = plan_with({seg("b", 20.0, 25.0), seg("b", 29.0, 34.0)});
    narration.sections[1].segments[1].kind = models::SegmentKind::Narration;
    CHECK(join_jump_cuts(narration, f.ctx) == 0);
}

TEST_CASE("a jump cut is only a warning, and not one in vertical formats", "[plan][validator]") {
    Fixture f;
    auto plan = f.valid_plan();
    plan.sections[1].segments = {seg("b", 20.0, 40.0), seg("b", 43.0, 60.0), seg("a", 14.0, 32.0)};
    const auto issues = validate_plan(plan, f.ctx);
    CHECK(mentions(issues, "gambar akan melompat"));
    CHECK_FALSE(has_errors(issues));  // plans made before this rule stay usable

    plan.sections[1].segments = {seg("b", 43.0, 60.0), seg("b", 20.0, 40.0), seg("a", 14.0, 32.0)};
    CHECK(mentions(validate_plan(plan, f.ctx), "gambar akan melompat"));  // backwards jumps too
    plan.sections[1].segments = {seg("b", 20.0, 40.0), seg("b", 40.0, 57.0), seg("a", 14.0, 32.0)};
    CHECK_FALSE(mentions(validate_plan(plan, f.ctx), "gambar akan melompat"));  // plays on seamlessly

    plan.sections[1].segments = {seg("b", 20.0, 40.0), seg("b", 43.0, 60.0), seg("a", 14.0, 32.0)};
    f.format.aspect = "9:16";
    CHECK_FALSE(mentions(validate_plan(plan, f.ctx), "gambar akan melompat"));
}

TEST_CASE("describe_issues lists errors before warnings and is capped", "[plan][validator]") {
    std::vector<PlanIssue> issues = {{IssueLevel::Warning, "", -1, "awas"}, {IssueLevel::Error, "", -1, "salah"}};
    CHECK(describe_issues(issues) == "- salah\n- (peringatan) awas\n");
    CHECK_THAT(describe_issues(issues, 1), ContainsSubstring("1 masalah lain"));
}
