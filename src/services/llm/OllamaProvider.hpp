#pragma once

#include <string>

#include "services/llm/ILlmProvider.hpp"
#include "services/llm/OllamaClient.hpp"

namespace tc {

// ILlmProvider on top of a local Ollama model, using Ollama's structured output (the request
// schema is passed as "format"). Validation and retries are done by request_json().
class OllamaProvider final : public ILlmProvider {
public:
    OllamaProvider(OllamaClient& client, std::string model, bool vision)
        : client_(client), model_(std::move(model)), vision_(vision) {}

    [[nodiscard]] std::string id() const override { return "ollama:" + model_; }
    [[nodiscard]] bool supports_images() const override { return vision_; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token stop) override;

private:
    OllamaClient& client_;
    std::string model_;
    bool vision_;
};

}  // namespace tc
