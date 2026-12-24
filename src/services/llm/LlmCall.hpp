#pragma once

#include <functional>
#include <map>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>

#include "core/Config.hpp"
#include "core/Error.hpp"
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

// Owns the Ollama client and creates the provider for a task from config.llm.routing.
// Until Phase 12 a "premium" task uses config.llm.fallback.
class LlmProviders {
public:
    LlmProviders(const Config& config, IHttpClient& http);
    ~LlmProviders();
    LlmProviders(const LlmProviders&) = delete;
    LlmProviders& operator=(const LlmProviders&) = delete;
    LlmProviders(LlmProviders&&) = delete;
    LlmProviders& operator=(LlmProviders&&) = delete;

    Result<std::unique_ptr<ILlmProvider>> for_task(std::string_view task);

    // Ollama, to free GPU memory before transcription and render.
    IModelReleaser& model_releaser();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// What stages receive: creates a provider for a task only when it is needed.
using LlmProviderFactory = std::function<Result<std::unique_ptr<ILlmProvider>>(std::string_view task)>;

}  // namespace tc
