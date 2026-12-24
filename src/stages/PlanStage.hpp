#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/Format.hpp"
#include "core/Models.hpp"
#include "core/PlanValidator.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/IStage.hpp"

namespace tc {

constexpr std::string_view kSummaryTask = "clip_summary";
constexpr std::string_view kStoryTask = "story_plan";
constexpr int kMaxPlanRepairs = 3;  // after the first plan: at most 3 rounds of feedback
constexpr std::size_t kMaxSpeechLinesChars = 3000;

// Everything a plan is checked against, loaded from the project folder.
struct PlanInputs {
    models::Project project;
    std::string output;  // video output id: the format id, or "<format>-<n>" (Shorts)
    VideoFormat format;
    models::ClipList clips;
    std::optional<models::Transcript> transcript;
    std::optional<models::SceneList> scenes;
    std::vector<std::string> places;
    std::optional<models::NarrationList> narration;

    [[nodiscard]] PlanContext context(double target_s) const;
    [[nodiscard]] double target_s() const;  // effective target for a new plan
    [[nodiscard]] std::filesystem::path plan_file(const Paths& paths, bool ai_snapshot = false) const;
    [[nodiscard]] bool main_output() const { return output == project.format; }
    // work/<project>/<file_name> for the main output, with the output id inserted otherwise.
    [[nodiscard]] std::filesystem::path output_file(const Paths& paths, std::string_view file_name) const;
};

// `format`: the edit plan's output id (a format id or "shorts-2"); empty = the project's format.
Result<PlanInputs> load_plan_inputs(const Paths& paths, const std::string& project, const std::string& format = "");

struct PlanCheck {
    models::EditPlan plan;
    std::vector<PlanIssue> issues;
};

// Loads edit_plan.<format>.json and validates it (schema first, then the plan rules) against
// the target stored in the plan.
Result<PlanCheck> check_plan_file(const Paths& paths, const PlanInputs& inputs);

// Tahap 4: map-reduce. Map: one summary per clip (clip_summaries.json, resumable). Reduce: the
// story LLM picks moments per story section; the plan is tidied (cuts out of sentences,
// section lengths), validated and sent back with the problems at most kMaxPlanRepairs times.
// The first valid AI plan is also kept as edit_plan.<format>.ai.json and never overwritten.
class PlanStage final : public IStage {
public:
    // `output`: the video output to plan; empty = the project's main format.
    explicit PlanStage(LlmProviderFactory llm, std::string output = "")
        : llm_(std::move(llm)), output_(std::move(output)) {}

    [[nodiscard]] std::string_view name() const override { return "plan"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    LlmProviderFactory llm_;
    std::string output_;
};

}  // namespace tc
