#include <deque>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "stages/PlanStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

json pick(const std::string& moment, double start, double end) {
    return {{"moment", moment}, {"start_s", start}, {"end_s", end}, {"reason", "momen bagus"}};
}

json section(const std::string& id, json moments) {
    return {{"id", id}, {"chapter_title", "Bab " + id}, {"music_mood", "hangat_keluarga"}, {"moments", moments}};
}

// Target for three 40 s clips: 0.6 x 120 s = 72 s; hook ~4 s, spot ~48 s, penutup 20 s.
// Moments: m1 clip a, m2 highlight of a, m3 clip b, m4 highlight of b, m5 clip c, m6 highlight of c.
json valid_answer(double spot_extra_end = 12.0) {
    return {{"sections",
             {section("hook", {pick("m1", 0, 4)}), section("spot", {pick("m1", 4, 40), pick("m3", 0, spot_extra_end)}),
              section("penutup", {pick("m5", 0, 20)})}}};
}

json too_short_answer() {
    return {{"sections",
             {section("hook", {pick("m1", 0, 4)}), section("spot", {pick("m1", 4, 22)}),
              section("penutup", {pick("m5", 0, 20)})}}};
}

struct Calls {
    int summaries{0};
    std::vector<LlmRequest> story_requests;
    std::deque<json> story_answers;
    bool summary_unavailable{false};
};

class FakeLlm final : public ILlmProvider {
public:
    FakeLlm(Calls& calls, std::string task) : calls_(calls), task_(std::move(task)) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        const models::GeneratedBy by{"ollama", "palsu", request.prompt, request.prompt_version};
        if (task_ == "clip_summary") {
            ++calls_.summaries;
            return LlmResponse{{{"summary", "Keluarga bermain di pantai."},
                                {"suggested_section", "spot"},
                                {"highlights", json::array({{{"start_s", 1.0}, {"end_s", 5.0}, {"why", "tawa"}}})}},
                               by};
        }
        calls_.story_requests.push_back(request);
        REQUIRE_FALSE(calls_.story_answers.empty());
        auto answer = calls_.story_answers.front();
        if (calls_.story_answers.size() > 1) {
            calls_.story_answers.pop_front();
        }
        return LlmResponse{answer, by};
    }

private:
    Calls& calls_;
    std::string task_;
};

struct PlanFixture : test::StageFixture {
    Calls calls;

    PlanFixture() {
        models::ClipList clips;
        for (const char* id : {"a", "b", "c"}) {
            models::Clip c;
            c.id = id;
            c.source_path = (footage / (std::string(id) + ".mp4")).string();
            c.duration_s = 40.0;
            c.device = "Kamera Contoh";
            clips.clips.push_back(c);
        }
        REQUIRE(save_document(project_dir() / "clips.json", clips).has_value());
    }

    PlanStage stage() {
        return PlanStage([this](std::string_view task) -> Result<std::unique_ptr<ILlmProvider>> {
            if (task == "clip_summary" && calls.summary_unavailable) {
                return make_error(ErrorCode::Network, "Ollama tidak bisa dihubungi.");
            }
            return std::unique_ptr<ILlmProvider>(std::make_unique<FakeLlm>(calls, std::string(task)));
        });
    }

    [[nodiscard]] fs::path plan_file(bool ai = false) const {
        return project_dir() / models::edit_plan_file("panduan_keluarga", ai);
    }
};

}  // namespace

TEST_CASE("plan summarises clips, repairs an invalid plan and keeps the first AI plan", "[plan]") {
    PlanFixture f;
    f.calls.story_answers = {too_short_answer(), valid_answer()};
    auto stage = f.stage();
    auto ctx = f.ctx();
    CHECK_FALSE(stage.is_complete(ctx));
    auto result = stage.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());

    CHECK(f.calls.summaries == 3);
    auto summaries = load_document<models::ClipSummaryList>(f.project_dir() / "clip_summaries.json");
    REQUIRE(summaries.has_value());
    CHECK(summaries->clips.size() == 3);
    CHECK(summaries->generated_by->prompt == "summarize_clip");

    REQUIRE(f.calls.story_requests.size() == 2);
    const auto& first = f.calls.story_requests[0];
    CHECK_THAT(first.user, ContainsSubstring("Target total: 72 detik"));
    CHECK_THAT(first.user, ContainsSubstring("m1 | a | 0.0–40.0"));
    CHECK_THAT(first.user, ContainsSubstring("sorotan"));  // highlight from the summary
    CHECK_THAT(first.user, ContainsSubstring("a (40 dtk, cocok untuk spot): Keluarga bermain di pantai."));
    CHECK_THAT(first.system, ContainsSubstring("hangat"));  // tone from style.yaml
    const auto& repair = f.calls.story_requests[1];
    CHECK_THAT(repair.user, ContainsSubstring("Masalah yang harus diperbaiki"));
    CHECK_THAT(repair.user, ContainsSubstring("Bagian \"spot\" berdurasi"));

    auto plan = load_document<models::EditPlan>(f.plan_file());
    REQUIRE(plan.has_value());
    CHECK(plan->format == "panduan_keluarga");
    CHECK(plan->target_duration_s == 72.0);
    REQUIRE(plan->sections.size() == 3);
    CHECK(plan->sections[1].title == "Spot wisata");
    CHECK(plan->sections[1].segments[0].id == "spot-1");
    CHECK(plan->generated_by->prompt == "plan_story");
    CHECK(test::read_file(f.plan_file(true)) == test::read_file(f.plan_file()));
    CHECK(stage.is_complete(ctx));

    // A fresh run makes a new plan but never touches the first AI plan.
    const auto ai_before = test::read_file(f.plan_file(true));
    f.calls.story_answers = {valid_answer(13.0)};
    ctx.fresh = true;
    REQUIRE(stage.run(ctx).has_value());
    CHECK(f.calls.summaries == 6);  // fresh: summarised again
    CHECK(test::read_file(f.plan_file(true)) == ai_before);
    CHECK(test::read_file(f.plan_file()) != ai_before);
}

TEST_CASE("plan gives up after the repairs and saves the last plan for plan-edit", "[plan]") {
    PlanFixture f;
    f.calls.story_answers = {too_short_answer()};
    auto stage = f.stage();
    auto ctx = f.ctx();
    auto result = stage.run(ctx);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().code == ErrorCode::Validation);
    CHECK_THAT(result.error().message, ContainsSubstring("travelcut plan-edit trip"));
    CHECK_THAT(result.error().message, ContainsSubstring("setelah 4 percobaan"));
    CHECK_THAT(result.error().detail, ContainsSubstring("spot"));
    CHECK(f.calls.story_requests.size() == 4);
    CHECK(fs::exists(f.plan_file()));
    CHECK_FALSE(fs::exists(f.plan_file(true)));
    CHECK_FALSE(stage.is_complete(ctx));

    auto inputs = load_plan_inputs(f.paths, "trip");
    REQUIRE(inputs.has_value());
    auto check = check_plan_file(f.paths, *inputs);
    REQUIRE(check.has_value());
    CHECK(has_errors(check->issues));
}

TEST_CASE("plan joins two close pieces of one clip from the AI", "[plan]") {
    PlanFixture f;
    f.calls.story_answers = {{{"sections",
                               {section("hook", {pick("m5", 30, 34)}),
                                section("spot", {pick("m1", 0, 8), pick("m1", 11, 18), pick("m3", 0, 30)}),
                                section("penutup", {pick("m5", 0, 20)})}}}};
    auto stage = f.stage();
    auto ctx = f.ctx();
    auto result = stage.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    CHECK(f.calls.story_requests.size() == 1);  // fixed without asking the AI again
    auto plan = load_document<models::EditPlan>(f.plan_file());
    REQUIRE(plan.has_value());
    REQUIRE(plan->sections[1].segments.size() == 2);
    CHECK(plan->sections[1].segments[0].start_s == 0.0);
    CHECK(plan->sections[1].segments[0].end_s == 18.0);
}

TEST_CASE("plan resumes clip summaries", "[plan]") {
    PlanFixture f;
    models::ClipSummaryList existing;
    existing.format = "panduan_keluarga";
    existing.clips = {models::ClipSummary{"a", "Sudah diringkas.", "hook", {}},
                      models::ClipSummary{"hilang", "Klip yang sudah dihapus.", "spot", {}}};
    REQUIRE(save_document(f.project_dir() / "clip_summaries.json", existing).has_value());
    f.calls.story_answers = {valid_answer()};
    auto stage = f.stage();
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    CHECK(f.calls.summaries == 2);
    auto summaries = load_document<models::ClipSummaryList>(f.project_dir() / "clip_summaries.json");
    REQUIRE(summaries->clips.size() == 3);
    CHECK(summaries->clips[0].summary == "Sudah diringkas.");
}

TEST_CASE("plan errors are actionable", "[plan]") {
    PlanFixture f;
    f.calls.summary_unavailable = true;
    auto stage = f.stage();
    auto ctx = f.ctx();
    auto offline = stage.run(ctx);
    REQUIRE_FALSE(offline.has_value());
    CHECK_THAT(offline.error().message, ContainsSubstring("Ollama"));
    CHECK(stage.name() == "plan");

    test::StageFixture empty;
    PlanStage other([](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
        return make_error(ErrorCode::Internal, "tidak dipakai");
    });
    auto empty_ctx = empty.ctx();
    auto no_clips = other.run(empty_ctx);
    REQUIRE_FALSE(no_clips.has_value());
    CHECK_THAT(no_clips.error().message, ContainsSubstring("travelcut run trip"));
    CHECK_FALSE(other.is_complete(empty_ctx));
}
