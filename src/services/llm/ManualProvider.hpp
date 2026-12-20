#pragma once

#include <functional>
#include <memory>
#include <string>

#include "core/Anonymizer.hpp"
#include "core/Paths.hpp"
#include "services/llm/ILlmProvider.hpp"

namespace tc {

// The provider used instead when the user skips a task ("Lewati, pakai model lokal").
using FallbackFactory = std::function<Result<std::unique_ptr<ILlmProvider>>()>;

// Paste mode (Fase 12): instead of calling a model, writes a prompt package to
// work/<project>/manual/ and stops the pipeline with ErrorCode::AwaitingAnswer. Once the user has
// pasted Claude's answer (validated by save_manual_answer), the same request gets that answer.
// Names are hidden with `anonymizer` before anything is written and put back in the answer.
class ManualProvider final : public ILlmProvider {
public:
    ManualProvider(const Paths& paths, std::string project, Anonymizer anonymizer, FallbackFactory fallback);

    [[nodiscard]] std::string id() const override { return "manual"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token stop) override;

private:
    const Paths& paths_;
    std::string project_;
    Anonymizer anonymizer_;
    FallbackFactory fallback_;
};

// "story_plan", or "story_plan-shorts-1" with a scope; only [a-z0-9_-].
std::string manual_task_key(const LlmRequest& request);

// Identifies a request: same prompt, same data (after hiding names), same schema.
std::string manual_request_hash(const LlmRequest& hidden);

// The text to paste into the Claude chat: instructions, data, schema and an example answer,
// laid out by prompts/manual_package.md.
Result<std::string> manual_prompt_package(const LlmRequest& hidden);

// A small answer of the right shape for `schema` (first enum value, one array item, ...).
nlohmann::json schema_example(const nlohmann::json& schema);

}  // namespace tc
