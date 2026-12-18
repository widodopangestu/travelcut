#include "services/llm/LlmCall.hpp"

#include <spdlog/spdlog.h>

#include "core/Embedded.hpp"
#include "core/Prompt.hpp"
#include "core/Schema.hpp"
#include "services/llm/OllamaClient.hpp"
#include "services/llm/OllamaProvider.hpp"

namespace tc {

namespace {

constexpr std::string_view kOllamaPrefix = "ollama:";
constexpr std::string_view kVisionTask = "vision_keyframe";

std::string retry_hint(const Error& error) {
    return "\n\nJawabanmu sebelumnya tidak bisa dipakai: " + error.message + "\n" + error.detail +
           "Jawab ulang hanya dengan JSON yang sesuai schema.";
}

}  // namespace

Result<LlmRequest> build_llm_request(std::string_view task, std::string_view prompt_name,
                                     const std::map<std::string, std::string>& values) {
    auto prompt = load_prompt(prompt_name);
    if (!prompt) {
        return tl::unexpected(prompt.error());
    }
    LlmRequest request;
    request.task = std::string(task);
    request.prompt = prompt->name;
    request.prompt_version = prompt->version;
    auto system = fill_template(prompt->system, values);
    auto user = fill_template(prompt->user, values);
    if (!system) {
        return tl::unexpected(system.error());
    }
    if (!user) {
        return tl::unexpected(user.error());
    }
    request.system = std::move(*system);
    request.user = std::move(*user);
    if (!prompt->schema.empty()) {
        const std::string file = prompt->schema + ".schema.json";
        const auto text = find_embedded(embedded::schema_files(), file);
        if (!text) {
            return make_error(ErrorCode::Internal,
                              "Schema jawaban " + file + " untuk prompt " + prompt->name + " tidak ditemukan.");
        }
        request.schema = nlohmann::json::parse(*text);
        request.schema.erase("$schema");
        request.schema.erase("$id");
        request.schema.erase("title");
    }
    return request;
}

Result<LlmResponse> request_json(ILlmProvider& provider, const LlmRequest& request, const std::stop_token& stop,
                                 int max_attempts) {
    if (!request.images_base64.empty() && !provider.supports_images()) {
        return make_error(ErrorCode::Internal, "Model " + provider.id() +
                                                   " tidak bisa membaca gambar. Pilih model "
                                                   "vision (mis. ollama:qwen2.5vl:3b) di llm.routing." +
                                                   request.task + " pada config.yaml.");
    }
    LlmRequest attempt = request;
    Error last{ErrorCode::Validation, "", ""};
    for (int i = 1; i <= max_attempts; ++i) {
        auto response = provider.complete_json(attempt, stop);
        if (!response) {
            if (response.error().code != ErrorCode::Parse) {
                return response;
            }
            last = response.error();
        } else {
            const auto violations = request.schema.is_null() ? std::vector<SchemaViolation>{}
                                                             : schema_violations(request.schema, response->value);
            if (violations.empty()) {
                return response;
            }
            last = Error{ErrorCode::Validation, "isinya tidak sesuai schema.", describe_violations(violations)};
        }
        spdlog::warn("Jawaban {} untuk {} tidak valid (percobaan {}/{}): {} {}", provider.id(), request.prompt, i,
                     max_attempts, last.message, last.detail);
        attempt.user = request.user + retry_hint(last);
    }
    return make_error(ErrorCode::Validation,
                      "Model " + provider.id() + " " + std::to_string(max_attempts) +
                          " kali memberi jawaban yang tidak sesuai format untuk " + request.prompt +
                          ". Coba jalankan lagi, atau pilih model lain di config.yaml.",
                      last.message + "\n" + last.detail);
}

struct LlmProviders::Impl {
    Impl(const Config& c, IHttpClient& http)
        : config(c), ollama(http, c.ollama.url, std::chrono::seconds(c.ollama.timeout_s), c.ollama.num_ctx) {}

    const Config& config;
    OllamaClient ollama;
};

LlmProviders::LlmProviders(const Config& config, IHttpClient& http) : impl_(std::make_unique<Impl>(config, http)) {}

IModelReleaser& LlmProviders::model_releaser() {
    return impl_->ollama;
}

LlmProviders::~LlmProviders() = default;

Result<std::unique_ptr<ILlmProvider>> LlmProviders::for_task(std::string_view task) {
    const auto& routing = impl_->config.llm.routing;
    const auto it = routing.find(std::string(task));
    if (it == routing.end() || it->second.empty()) {
        return make_error(ErrorCode::Validation,
                          "Pengaturan llm.routing." + std::string(task) + " belum diisi di config.yaml.");
    }
    std::string route = it->second;
    if (route == "premium") {
        route = impl_->config.llm.fallback;  // ManualProvider arrives in Phase 12
    }
    if (!route.starts_with(kOllamaPrefix) || route.size() == kOllamaPrefix.size()) {
        return make_error(ErrorCode::Validation, "Pengaturan llm.routing." + std::string(task) + " = \"" + route +
                                                     "\" tidak dikenal. Tulis seperti ollama:qwen2.5:7b.");
    }
    return std::unique_ptr<ILlmProvider>(
        std::make_unique<OllamaProvider>(impl_->ollama, route.substr(kOllamaPrefix.size()), task == kVisionTask));
}

}  // namespace tc
