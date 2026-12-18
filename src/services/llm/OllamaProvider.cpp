#include "services/llm/OllamaProvider.hpp"

namespace tc {

namespace {
constexpr std::size_t kMaxDetail = 500;
}  // namespace

Result<LlmResponse> OllamaProvider::complete_json(const LlmRequest& request, std::stop_token stop) {
    OllamaChatRequest chat;
    chat.model = model_;
    chat.system = request.system;
    chat.user = request.user;
    chat.images_base64 = request.images_base64;
    chat.format = request.schema.is_null() ? nlohmann::json("json") : request.schema;
    auto content = client_.chat(chat, std::move(stop));
    if (!content) {
        return tl::unexpected(content.error());
    }
    auto value = nlohmann::json::parse(*content, nullptr, false);
    if (value.is_discarded()) {
        return make_error(ErrorCode::Parse, "Jawaban model " + model_ + " bukan JSON.", content->substr(0, kMaxDetail));
    }
    return LlmResponse{std::move(value), models::GeneratedBy{"ollama", model_, request.prompt, request.prompt_version}};
}

}  // namespace tc
