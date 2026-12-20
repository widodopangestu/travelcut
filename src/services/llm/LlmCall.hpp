#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Paths.hpp"
#include "services/GpuScheduler.hpp"
#include "services/HttpClient.hpp"
#include "services/llm/ILlmProvider.hpp"

namespace tc {

constexpr int kMaxLlmAttempts = 3;

// Builds a request from prompts/<prompt_name>.md: fills {{placeholders}} and loads the answer
// schema named in the prompt's front matter.
Result<LlmRequest> build_llm_request(std::string_view task, std::string_view prompt_name,
                                     const std::map<std::string, std::string>& values);

// Sends the request and validates the answer against request.schema. An answer that is not
// JSON or breaks the schema is retried (at most kMaxLlmAttempts in total) with the problem
// appended to the prompt. Connection problems are not retried.
Result<LlmResponse> request_json(ILlmProvider& provider, const LlmRequest& request, const std::stop_token& stop,
                                 int max_attempts = kMaxLlmAttempts);

// Where paste-mode packages go: the project a pipeline run (or shot job) works on.
struct ManualContext {
    const Paths* paths{nullptr};
    std::string project;
};

// Owns the Ollama client and creates the provider for a task from config.llm.routing:
//   "ollama:<model>"  that local model
//   "premium"         llm.premium_provider: "manual" -> ManualProvider (paste mode; needs a
//                     project, otherwise the fallback), "none" -> llm.fallback.
//                     "claude_code" and "anthropic_api" are reserved for later and refused.
class LlmRouter {
public:
    LlmRouter(const Config& config, IHttpClient& http, std::optional<ManualContext> manual = std::nullopt);
    ~LlmRouter();
    LlmRouter(const LlmRouter&) = delete;
    LlmRouter& operator=(const LlmRouter&) = delete;
    LlmRouter(LlmRouter&&) = delete;
    LlmRouter& operator=(LlmRouter&&) = delete;

    Result<std::unique_ptr<ILlmProvider>> for_task(std::string_view task);

    // "ollama:qwen2.5:7b", "manual" or the fallback model: what for_task would use.
    [[nodiscard]] std::string provider_for(std::string_view task) const;

    // Ollama, to free GPU memory before transcription and render.
    IModelReleaser& model_releaser();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// What stages receive: creates a provider for a task only when it is needed.
using LlmProviderFactory = std::function<Result<std::unique_ptr<ILlmProvider>>(std::string_view task)>;

}  // namespace tc
