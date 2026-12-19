#include <deque>
#include <set>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "core/PlanValidator.hpp"
#include "core/ShortsPlanner.hpp"
#include "stages/OutputStages.hpp"
#include "stages/PlanStage.hpp"
#include "stages/ShortsPlanStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

Moment moment(const std::string& id, const std::string& clip, double length, double beauty, double fun,
              const std::string& category = "aktivitas") {
    Moment m;
    m.id = id;
    m.clip_id = clip;
    m.start_s = 0.0;
    m.end_s = length;
    m.category = category;
    m.scores = models::SceneScores{beauty, fun, fun};
    m.description = "Momen " + id + " di pantai";
    return m;
}

VideoFormat shorts_format() {
    test::TempDir dir;
    const Paths paths(dir.path());
    auto f = load_format(paths, "shorts");
    REQUIRE(f.has_value());
    return *f;
}

std::vector<Moment> beach_moments() {
    std::vector<Moment> out;
    for (int i = 1; i <= 10; ++i) {
        out.push_back(moment("m" + std::to_string(i), "c" + std::to_string((i + 1) / 2), 12.0, i % 7, i % 5));
    }
    out[9].category = "establishing";
    out[9].scores->beauty = 9.0;
    return out;
}

}  // namespace

TEST_CASE("rule-based Shorts start from different clips and fill every required section", "[shorts]") {
    const auto format = shorts_format();
    const auto moments = beach_moments();
    const auto picks = pick_shorts(moments, format, 45.0, 3, models::Theme::Beach);
    REQUIRE(picks.size() == 3);
    CHECK(check_short_picks(picks, moments, format, 3).empty());

    std::set<std::string> seed_clips;
    for (const auto& p : picks) {
        const auto& hook = p.sections.at("hook");
        REQUIRE(hook.size() == 1);
        const auto seed = std::ranges::find_if(moments, [&](const Moment& m) { return m.id == hook.front(); });
        seed_clips.insert(seed->clip_id);
        CHECK(p.music_mood == "pantai_ceria");
        CHECK_FALSE(p.title.empty());
        CHECK_FALSE(p.sections.at("isi").empty());
        CHECK(p.sections.at("isi").size() <= 8);
    }
    CHECK(seed_clips.size() == 3);
    // The calm, beautiful establishing shot ends the first Short.
    CHECK(picks.front().sections.at("penutup") == std::vector<std::string>{"m10"});

    const auto plan = build_short_plan(picks.front(), moments, format, "shorts-1", 45.0);
    CHECK(plan.format == "shorts-1");
    CHECK(plan.title.has_value());
    REQUIRE(plan.sections.size() == 3);
    CHECK_THAT(plan_duration(plan), WithinAbs(45.0, 2.0));
    for (const auto& s : plan.sections) {
        for (const auto& seg : s.segments) {
            CHECK(seg.end_s - seg.start_s >= format.min_segment_s - 1e-9);
            CHECK(seg.start_s >= 0.0);
            CHECK(seg.end_s <= 12.0 + 1e-9);
        }
    }
}

TEST_CASE("rule-based Shorts handle little or problematic footage", "[shorts]") {
    const auto format = shorts_format();
    CHECK(pick_shorts({}, format, 45.0, 3, models::Theme::Beach).empty());
    CHECK(pick_shorts(beach_moments(), format, 45.0, 0, models::Theme::Beach).empty());

    // Only problematic moments: still picked, rather than nothing.
    auto bad = beach_moments();
    for (auto& m : bad) {
        m.problems = "goyang";
    }
    CHECK(pick_shorts(bad, format, 45.0, 1, models::Theme::Mountain).size() == 1);

    // Two moments for three Shorts: seeds are reused once the footage runs out.
    const std::vector<Moment> two{moment("m1", "a", 30.0, 5, 5), moment("m2", "b", 30.0, 6, 6)};
    const auto picks = pick_shorts(two, format, 45.0, 3, models::Theme::Other);
    REQUIRE(picks.size() == 3);
    CHECK(picks[0].music_mood == format.music_moods.front());
}

TEST_CASE("Short picks are checked like an LLM answer", "[shorts]") {
    const auto format = shorts_format();
    const auto moments = beach_moments();
    const json answer = {{"shorts",
                          {{{"title", "Harga tiket cuma Rp10.000!"},
                            {"music_mood", "lagu_aneh"},
                            {"sections", {{"hook", {"m1"}}, {"isi", {"m2", "m2", "m99"}}, {"bonus", {"m3"}}}}}}}};
    const auto picks = picks_from_answer(answer);
    REQUIRE(picks.size() == 1);
    const auto problems = check_short_picks(picks, moments, format, 2);
    std::string all;
    for (const auto& p : problems) {
        all += p + "\n";
    }
    CHECK_THAT(all, ContainsSubstring("Harus ada tepat 2 Shorts"));
    CHECK_THAT(all, ContainsSubstring("bagian \"bonus\" tidak ada"));
    CHECK_THAT(all, ContainsSubstring("m99 tidak ada"));
    CHECK_THAT(all, ContainsSubstring("m2 dipakai lebih dari sekali"));
    CHECK_THAT(all, ContainsSubstring("bagian wajib \"penutup\" kosong"));
    CHECK_THAT(all, ContainsSubstring("mood musik \"lagu_aneh\""));
    CHECK_THAT(all, ContainsSubstring("judul memuat"));

    const auto text = short_moments_text({moment("m1", "a", 8.0, 7, 6)});
    CHECK_THAT(text, ContainsSubstring("m1 | 8 dtk | aktivitas | 7/6/6 | Momen m1 di pantai"));
    auto talking = moment("m2", "a", 8.0, 7, 6);
    talking.scores.reset();
    talking.speech = "Wah ombaknya besar!";
    talking.problems = "gelap";
    CHECK_THAT(short_moments_text({talking}), ContainsSubstring("| - |"));
    CHECK_THAT(short_moments_text({talking}), ContainsSubstring("\"Wah ombaknya besar!\" | masalah: gelap"));
}

TEST_CASE("a Short plan keeps speech from its start and centres other moments", "[shorts]") {
    const auto format = shorts_format();
    auto talk = moment("m1", "a", 30.0, 5, 5);
    talk.speech = "Halo semua!";
    const auto quiet = moment("m2", "b", 30.0, 5, 5);
    ShortPick pick;
    pick.sections = {{"hook", {"m1"}}, {"isi", {"m2"}}, {"penutup", {"m2", "unknown"}}};
    const auto plan = build_short_plan(pick, {talk, quiet}, format, "shorts-2", 45.0);
    REQUIRE(plan.sections.size() == 3);
    CHECK(plan.sections[0].segments[0].start_s == 0.0);
    const auto& isi = plan.sections[1].segments[0];
    CHECK_THAT((isi.start_s + isi.end_s) / 2.0, WithinAbs(15.0, 1e-6));
    CHECK_FALSE(plan.title.has_value());
}

// ------------------------------------------------------------------ stage

namespace {

struct Llm {
    std::deque<json> answers;
    std::vector<LlmRequest> requests;
    bool down{false};
};

class ScriptedLlm final : public ILlmProvider {
public:
    explicit ScriptedLlm(Llm& llm) : llm_(llm) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        llm_.requests.push_back(request);
        REQUIRE_FALSE(llm_.answers.empty());
        auto answer = llm_.answers.front();
        if (llm_.answers.size() > 1) {
            llm_.answers.pop_front();
        }
        return LlmResponse{answer, models::GeneratedBy{"ollama", "palsu", request.prompt, request.prompt_version}};
    }

private:
    Llm& llm_;
};

json short_answer(const std::string& hook, const std::vector<std::string>& body, const std::string& end) {
    return {{"title", "Seru main ombak"},
            {"music_mood", "energik"},
            {"sections", {{"hook", {hook}}, {"isi", body}, {"penutup", {end}}}}};
}

json valid_answer() {
    return {{"shorts",
             {short_answer("m1", {"m2", "m3"}, "m4"), short_answer("m5", {"m6", "m7"}, "m8"),
              short_answer("m9", {"m10", "m11"}, "m12")}}};
}

struct ShortsFixture : test::StageFixture {
    Llm llm;

    ShortsFixture() {
        auto project = load_project(paths, this->project);
        REQUIRE(project.has_value());
        project->extra_formats = {"shorts"};
        REQUIRE(save_project(paths, *project).has_value());
        models::ClipList clips;
        for (int i = 1; i <= 12; ++i) {
            models::Clip c;
            c.id = "c" + std::to_string(i);
            c.source_path = (footage / (c.id + ".mp4")).string();
            c.duration_s = 16.0;
            c.width = 1920;
            c.height = 1080;
            clips.clips.push_back(c);
        }
        REQUIRE(save_document(project_dir() / "clips.json", clips).has_value());
    }

    ShortsPlanStage stage(bool ai = true) {
        return ShortsPlanStage(
            [this](std::string_view task) -> Result<std::unique_ptr<ILlmProvider>> {
                CHECK(task == kShortsTask);
                if (llm.down) {
                    return make_error(ErrorCode::Network, "Ollama tidak bisa dihubungi.");
                }
                return std::unique_ptr<ILlmProvider>(std::make_unique<ScriptedLlm>(llm));
            },
            "shorts", ai);
    }

    [[nodiscard]] fs::path plan(int n, bool ai = false) const {
        return project_dir() / models::edit_plan_file("shorts-" + std::to_string(n), ai);
    }
};

}  // namespace

TEST_CASE("the Shorts stage plans three Shorts with one AI answer", "[shorts][plan]") {
    ShortsFixture f;
    f.llm.answers = {valid_answer()};
    auto stage = f.stage();
    auto ctx = f.ctx();
    CHECK_FALSE(stage.is_complete(ctx));
    auto result = stage.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    REQUIRE(f.llm.requests.size() == 1);
    const auto& request = f.llm.requests.front();
    CHECK(request.prompt == "shorts_plan");
    CHECK_THAT(request.user, ContainsSubstring("m1 | 16 dtk"));
    CHECK_THAT(request.user, ContainsSubstring("3"));
    for (int n = 1; n <= 3; ++n) {
        auto plan = load_document<models::EditPlan>(f.plan(n));
        REQUIRE(plan.has_value());
        CHECK(plan->format == "shorts-" + std::to_string(n));
        CHECK(plan->title == "Seru main ombak");
        CHECK(plan->generated_by->prompt == "shorts_plan");
        CHECK(fs::exists(f.plan(n, true)));
    }
    CHECK(stage.is_complete(ctx));

    // A valid Short is kept on the next run (it may have been edited by hand).
    const auto before = test::read_file(f.plan(2));
    f.llm.answers = {valid_answer()};
    REQUIRE(stage.run(ctx).has_value());
    CHECK(test::read_file(f.plan(2)) == before);
}

TEST_CASE("rule-based Shorts fill hook and ending from several short phone clips", "[shorts][plan]") {
    ShortsFixture f;
    models::ClipList clips;
    for (int i = 1; i <= 30; ++i) {
        models::Clip c;
        c.id = "hp" + std::to_string(i);
        c.source_path = (f.footage / (c.id + ".mp4")).string();
        c.duration_s = 4.0 + (i % 3);  // 4-6 s, shorter than the 9 s hook
        c.width = 1920;
        c.height = 1080;
        clips.clips.push_back(c);
    }
    REQUIRE(save_document(f.project_dir() / "clips.json", clips).has_value());
    auto stage = f.stage(false);
    auto ctx = f.ctx();
    auto result = stage.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    for (int n = 1; n <= 3; ++n) {
        auto plan = load_document<models::EditPlan>(f.plan(n));
        REQUIRE(plan.has_value());
        CHECK(plan->sections.front().segments.size() >= 2);
    }
}

TEST_CASE("the Shorts stage repairs a wrong answer, then falls back to rules", "[shorts][plan]") {
    ShortsFixture f;
    json wrong = valid_answer();
    wrong["shorts"][0]["sections"]["isi"] = {"m99"};
    f.llm.answers = {wrong};  // always wrong
    auto stage = f.stage();
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    CHECK(f.llm.requests.size() == static_cast<std::size_t>(kMaxPlanRepairs + 1));
    CHECK_THAT(f.llm.requests[1].user, ContainsSubstring("m99 tidak ada"));
    for (int n = 1; n <= 3; ++n) {
        auto plan = load_document<models::EditPlan>(f.plan(n));
        REQUIRE(plan.has_value());
        CHECK_FALSE(plan->generated_by.has_value());  // rule-based
        CHECK_FALSE(fs::exists(f.plan(n, true)));
    }
}

TEST_CASE("the Shorts stage works without AI and explains missing footage", "[shorts][plan]") {
    ShortsFixture f;
    f.llm.down = true;
    auto stage = f.stage();
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    CHECK(fs::exists(f.plan(3)));

    ShortsFixture empty;
    REQUIRE(save_document(empty.project_dir() / "clips.json", models::ClipList{}).has_value());
    auto no_ai = empty.stage(false);
    auto ctx2 = empty.ctx();
    auto result = no_ai.run(ctx2);
    REQUIRE_FALSE(result.has_value());
    CHECK_THAT(result.error().message, ContainsSubstring("belum punya klip"));
}

TEST_CASE("outputs are selected per format and per Short", "[shorts][outputs]") {
    ShortsFixture f;
    auto all = select_outputs(f.paths, f.project, "");
    REQUIRE(all.has_value());
    REQUIRE(all->size() == 4);
    CHECK(all->front().id == "panduan_keluarga");
    CHECK(all->front().main);
    CHECK((*all)[3].id == "shorts-3");
    CHECK((*all)[3].index == 3);
    CHECK(output_label(f.paths, (*all)[1]) == "Shorts 1");

    auto shorts = select_outputs(f.paths, f.project, "shorts");
    REQUIRE(shorts.has_value());
    CHECK(shorts->size() == 3);
    auto one = select_outputs(f.paths, f.project, "shorts-2");
    REQUIRE(one.has_value());
    REQUIRE(one->size() == 1);
    CHECK(one->front().id == "shorts-2");
    auto missing = select_outputs(f.paths, f.project, "sinematik");
    REQUIRE_FALSE(missing.has_value());
    CHECK_THAT(missing.error().message, ContainsSubstring("shorts-1"));

    CHECK(format_of_output("shorts-2") == "shorts");
    CHECK(format_of_output("panduan_keluarga") == "panduan_keluarga");
    CHECK(models::output_file_name("music.json", "shorts-1", "panduan_keluarga") == "music.shorts-1.json");
    CHECK(models::output_file_name("music.json", "panduan_keluarga", "panduan_keluarga") == "music.json");
}

namespace {

class CountingStage final : public IStage {
public:
    CountingStage(int& runs, bool& done, bool fail) : runs_(runs), done_(done), fail_(fail) {}
    [[nodiscard]] std::string_view name() const override { return "x"; }
    [[nodiscard]] bool is_complete(const StageContext& /*ctx*/) const override { return done_; }
    Result<void> run(StageContext& ctx) override {
        ++runs_;
        ctx.report("x", 50.0, "setengah");
        if (fail_) {
            return make_error(ErrorCode::Validation, "rusak");
        }
        done_ = true;
        return {};
    }

private:
    int& runs_;
    bool& done_;
    bool fail_;
};

}  // namespace

TEST_CASE("a per-output stage runs only unfinished outputs and names them", "[outputs]") {
    test::StageFixture f;
    int runs_a = 0;
    int runs_b = 0;
    bool done_a = true;
    bool done_b = false;
    bool fail_b = false;
    PerOutputStage stage("render", [&](const StageContext&) -> Result<std::vector<PerOutputStage::Unit>> {
        std::vector<PerOutputStage::Unit> units;
        units.push_back({"Panduan", std::make_unique<CountingStage>(runs_a, done_a, false)});
        units.push_back({"Shorts 1", std::make_unique<CountingStage>(runs_b, done_b, fail_b)});
        return units;
    });
    auto ctx = f.ctx();
    CHECK(stage.name() == "render");
    CHECK_FALSE(stage.is_complete(ctx));
    REQUIRE(stage.run(ctx).has_value());
    CHECK(runs_a == 0);
    CHECK(runs_b == 1);
    CHECK(stage.is_complete(ctx));
    REQUIRE_FALSE(f.progress.empty());
    CHECK_THAT(f.progress.back().message + f.progress.front().message, ContainsSubstring("Shorts 1"));

    ctx.fresh = true;
    done_b = false;
    fail_b = true;
    auto failed = stage.run(ctx);
    REQUIRE_FALSE(failed.has_value());
    CHECK(runs_a == 1);
    CHECK_THAT(failed.error().message, ContainsSubstring("Shorts 1"));

    PerOutputStage broken("plan", [](const StageContext&) -> Result<std::vector<PerOutputStage::Unit>> {
        return make_error(ErrorCode::NotFound, "format hilang");
    });
    CHECK_FALSE(broken.is_complete(ctx));
    CHECK_FALSE(broken.run(ctx).has_value());
}
