#pragma once

#include <string>

#include "services/llm/LlmCall.hpp"
#include "stages/IStage.hpp"

namespace tc {

constexpr std::string_view kShortsTask = "shorts_plan";

// Plans every Short of a Shorts format (edit_plan.shorts-1.json … shorts-N.json) at once, so
// each gets its own moments. The LLM (prompts/shorts_plan.md) picks moments per section, at most
// kMaxPlanRepairs rounds of feedback; the program cuts the pieces, tidies and validates them.
// Without AI, when the LLM fails, or for a Short that stays invalid, the rule-based picks are
// used. The first valid AI plans are also kept as .ai.json.
class ShortsPlanStage final : public IStage {
public:
    ShortsPlanStage(LlmProviderFactory llm, std::string format, bool use_ai = true)
        : llm_(std::move(llm)), format_(std::move(format)), use_ai_(use_ai) {}

    [[nodiscard]] std::string_view name() const override { return "plan"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    LlmProviderFactory llm_;
    std::string format_;
    bool use_ai_;
};

}  // namespace tc
