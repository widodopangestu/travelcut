#pragma once

#include <stop_token>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/Models.hpp"

namespace tc {

// One structured-output request. Prompts come from prompts/*.md only; the answer must match
// `schema`. Callers validate and retry (max 3x) on top of this interface.
struct LlmRequest {
    std::string task;    // routing key, e.g. "clip_summary"
    std::string prompt;  // prompts/<prompt>.md
    int prompt_version{0};
    std::string system;
    std::string user;
    nlohmann::json schema;
    std::vector<std::string> images_base64;  // only for local vision models
    // Paste mode: what the request is about when a task runs more than once per project (e.g. the
    // output id for story_plan). Part of the manual/ file names; "" = the task alone.
    std::string scope;
    // Repair rounds: what was wrong with the previous answer, as "- ..." lines for the user. The
    // model reads the same list in `user`; "" = first round.
    std::string problems{};
};

struct LlmResponse {
    nlohmann::json value;
    models::GeneratedBy generated_by;
};

// Every LLM call in the pipeline goes through this interface; stages never talk to Ollama
// directly. Implementations: OllamaProvider (Phase 3) and ManualProvider (Phase 12); LlmRouter
// picks one per task.
class ILlmProvider {
public:
    ILlmProvider() = default;
    virtual ~ILlmProvider() = default;
    ILlmProvider(const ILlmProvider&) = delete;
    ILlmProvider& operator=(const ILlmProvider&) = delete;
    ILlmProvider(ILlmProvider&&) = delete;
    ILlmProvider& operator=(ILlmProvider&&) = delete;

    [[nodiscard]] virtual std::string id() const = 0;
    [[nodiscard]] virtual bool supports_images() const = 0;
    virtual Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token stop) = 0;
};

}  // namespace tc
