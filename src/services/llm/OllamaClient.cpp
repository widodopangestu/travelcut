#include "services/llm/OllamaClient.hpp"

#include <spdlog/spdlog.h>

namespace tc {

namespace {

constexpr std::size_t kMaxDetail = 500;
constexpr long kHttpOk = 200;
constexpr long kHttpNotFound = 404;

std::string shorten(const std::string& text) {
    return text.size() <= kMaxDetail ? text : text.substr(0, kMaxDetail) + "...";
}

}  // namespace

OllamaClient::OllamaClient(IHttpClient& http, std::string base_url, std::chrono::milliseconds timeout, int num_ctx)
    : http_(http), base_url_(std::move(base_url)), timeout_(timeout), num_ctx_(num_ctx) {
    while (!base_url_.empty() && base_url_.back() == '/') {
        base_url_.pop_back();
    }
}

nlohmann::json OllamaClient::chat_body(const OllamaChatRequest& request, int num_ctx) {
    nlohmann::json messages = nlohmann::json::array();
    if (!request.system.empty()) {
        messages.push_back({{"role", "system"}, {"content", request.system}});
    }
    nlohmann::json user = {{"role", "user"}, {"content", request.user}};
    if (!request.images_base64.empty()) {
        user["images"] = request.images_base64;
    }
    messages.push_back(std::move(user));
    nlohmann::json body = {{"model", request.model},
                           {"messages", std::move(messages)},
                           {"stream", false},
                           {"options", {{"temperature", request.temperature}}}};
    if (!request.format.is_null()) {
        body["format"] = request.format;
    }
    if (num_ctx > 0) {
        body["options"]["num_ctx"] = num_ctx;
    }
    return body;
}

Result<std::string> OllamaClient::chat(const OllamaChatRequest& request, std::stop_token stop) {
    const std::string url = base_url_ + "/api/chat";
    spdlog::debug("Ollama chat model={} images={}", request.model, request.images_base64.size());
    auto response = http_.post_json(url, chat_body(request, num_ctx_).dump(), timeout_, std::move(stop));
    if (!response) {
        const auto& e = response.error();
        if (e.code == ErrorCode::Cancelled) {
            return tl::unexpected(e);
        }
        if (e.code == ErrorCode::Timeout) {
            return make_error(ErrorCode::Timeout,
                              "Ollama tidak menjawab dalam " + std::to_string(timeout_.count() / 1000) +
                                  " detik (model " + request.model +
                                  "). Model mungkin terlalu berat untuk komputer ini: pilih model yang lebih "
                                  "kecil di config.yaml atau naikkan ollama.timeout_s.",
                              e.detail);
        }
        return make_error(ErrorCode::Network,
                          "Ollama tidak bisa dihubungi di " + base_url_ +
                              ". Pastikan aplikasi Ollama sedang berjalan dan alamat ollama.url di config.yaml "
                              "benar (lihat docs/panduan/01-instalasi.md), lalu cek dengan: travelcut doctor",
                          e.detail);
    }
    if (response->status == kHttpNotFound) {
        return make_error(
            ErrorCode::NotFound,
            "Model " + request.model + " belum ada di Ollama. Unduh dulu dengan: ollama pull " + request.model,
            shorten(response->body));
    }
    if (response->status != kHttpOk) {
        return make_error(ErrorCode::Network,
                          "Ollama menolak permintaan (HTTP " + std::to_string(response->status) + ", model " +
                              request.model + "). Lihat log untuk rinciannya.",
                          shorten(response->body));
    }
    const auto body = nlohmann::json::parse(response->body, nullptr, false);
    if (body.is_discarded() || !body.is_object() || !body.contains("message") || !body["message"].contains("content") ||
        !body["message"]["content"].is_string()) {
        return make_error(ErrorCode::Parse, "Jawaban Ollama tidak bisa dibaca (model " + request.model + ").",
                          shorten(response->body));
    }
    return body["message"]["content"].get<std::string>();
}

}  // namespace tc
