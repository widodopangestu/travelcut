#pragma once

#include <chrono>
#include <stop_token>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "services/GpuScheduler.hpp"
#include "services/HttpClient.hpp"

namespace tc {

struct OllamaChatRequest {
    std::string model;
    std::string system;
    std::string user;
    std::vector<std::string> images_base64;
    nlohmann::json format;  // JSON schema for structured output; null = free text
    double temperature{0.2};
};

// Thin client for the local Ollama REST API (POST /api/chat, stream off). Errors are worded
// for the user: Ollama not running, model not pulled, too slow.
class OllamaClient final : public IModelReleaser {
public:
    // num_ctx: context length asked from Ollama (its own default is too small for long prompts);
    // 0 keeps Ollama's default.
    OllamaClient(IHttpClient& http, std::string base_url, std::chrono::milliseconds timeout, int num_ctx = 0);

    // Returns message.content of the answer.
    Result<std::string> chat(const OllamaChatRequest& request, std::stop_token stop);

    // GET /api/ps, then keep_alive 0 for every loaded model, so render and transcription get
    // the GPU memory.
    Result<std::vector<std::string>> release_models() override;

    [[nodiscard]] static nlohmann::json chat_body(const OllamaChatRequest& request, int num_ctx = 0);
    [[nodiscard]] const std::string& base_url() const { return base_url_; }

private:
    IHttpClient& http_;
    std::string base_url_;
    std::chrono::milliseconds timeout_;
    int num_ctx_;
};

}  // namespace tc
