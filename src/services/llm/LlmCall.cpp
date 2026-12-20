#include "services/llm/LlmCall.hpp"

#include <spdlog/spdlog.h>

#include "core/Anonymizer.hpp"
#include "core/Document.hpp"
#include "core/Embedded.hpp"
#include "core/Models.hpp"
#include "core/Prompt.hpp"
#include "core/Schema.hpp"
#include "services/llm/ManualProvider.hpp"
#include "services/llm/OllamaClient.hpp"
#include "services/llm/OllamaProvider.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::string_view kOllamaPrefix = "ollama:";
constexpr std::string_view kVisionTask = "vision_keyframe";
constexpr std::string_view kPremiumRoute = "premium";
constexpr std::string_view kManualProvider = "manual";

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

struct LlmRouter::Impl {
    Impl(const Config& c, IHttpClient& http, std::optional<ManualContext> m)
        : config(c),
          ollama(http, c.ollama.url, std::chrono::seconds(c.ollama.timeout_s), c.ollama.num_ctx),
          manual(std::move(m).value_or(ManualContext{})) {}

    Result<std::unique_ptr<ILlmProvider>> ollama_provider(std::string_view task, const std::string& route,
                                                          const std::string& setting) {
        if (!route.starts_with(kOllamaPrefix) || route.size() == kOllamaPrefix.size()) {
            return make_error(ErrorCode::Validation, "Pengaturan " + setting + " = \"" + route +
                                                         "\" tidak dikenal. Tulis seperti ollama:qwen2.5:7b.");
        }
        return std::unique_ptr<ILlmProvider>(
            std::make_unique<OllamaProvider>(ollama, route.substr(kOllamaPrefix.size()), task == kVisionTask));
    }

    // Names to hide: data/glossary.yaml plus the members of the project's trip brief.
    [[nodiscard]] Anonymizer anonymizer() const {
        if (!config.llm.anonymize_names || manual.paths == nullptr) {
            return {};
        }
        std::optional<Glossary> glossary;
        if (auto loaded = load_glossary(manual.paths->glossary_file())) {
            glossary = std::move(*loaded);
        }
        std::optional<models::Brief> brief;
        const auto brief_file =
            manual.paths->project_dir(manual.project) / std::string(models::DocumentTraits<models::Brief>::file_name);
        std::error_code ec;
        if (fs::exists(brief_file, ec)) {
            if (auto loaded = load_document<models::Brief>(brief_file)) {
                brief = std::move(*loaded);
            } else {
                spdlog::warn("Anggota keluarga di {} tidak terbaca: {}", brief_file.string(), loaded.error().message);
            }
        }
        return Anonymizer::from(glossary ? &*glossary : nullptr, brief ? &brief->members : nullptr);
    }

    const Config& config;
    OllamaClient ollama;
    ManualContext manual;  // paths == nullptr: no project (paste mode is not possible)
};

LlmRouter::LlmRouter(const Config& config, IHttpClient& http, std::optional<ManualContext> manual)
    : impl_(std::make_unique<Impl>(config, http, std::move(manual))) {}

IModelReleaser& LlmRouter::model_releaser() {
    return impl_->ollama;
}

LlmRouter::~LlmRouter() = default;

std::string LlmRouter::provider_for(std::string_view task) const {
    const auto& llm = impl_->config.llm;
    const auto it = llm.routing.find(std::string(task));
    if (it == llm.routing.end()) {
        return {};
    }
    if (it->second != kPremiumRoute) {
        return it->second;
    }
    if (llm.premium_provider == kManualProvider && impl_->manual.paths != nullptr) {
        return std::string(kManualProvider);
    }
    return llm.fallback;
}

Result<std::unique_ptr<ILlmProvider>> LlmRouter::for_task(std::string_view task) {
    const auto& llm = impl_->config.llm;
    const auto it = llm.routing.find(std::string(task));
    if (it == llm.routing.end() || it->second.empty()) {
        return make_error(ErrorCode::Validation,
                          "Pengaturan llm.routing." + std::string(task) + " belum diisi di config.yaml.");
    }
    const std::string setting = "llm.routing." + std::string(task);
    if (it->second != kPremiumRoute) {
        return impl_->ollama_provider(task, it->second, setting);
    }
    if (task == kVisionTask) {
        return make_error(ErrorCode::Validation, "Tugas " + std::string(task) +
                                                     " mengirim gambar dan tidak boleh diarahkan ke premium. Pilih "
                                                     "model vision lokal di config.yaml.");
    }
    const std::string task_name(task);
    auto fallback = [this, task_name]() {
        return impl_->ollama_provider(task_name, impl_->config.llm.fallback, "llm.fallback");
    };
    if (llm.premium_provider == kManualProvider) {
        if (impl_->manual.paths == nullptr) {
            return fallback();  // no project to keep a prompt package in (e.g. the music bank)
        }
        return std::unique_ptr<ILlmProvider>(std::make_unique<ManualProvider>(
            *impl_->manual.paths, impl_->manual.project, impl_->anonymizer(), fallback));
    }
    if (llm.premium_provider == "none") {
        return fallback();
    }
    if (llm.premium_provider == "claude_code" || llm.premium_provider == "anthropic_api") {
        return make_error(ErrorCode::Unsupported, "llm.premium_provider = " + llm.premium_provider +
                                                      " belum tersedia. Pakai manual (tempel ke chat Claude) atau "
                                                      "none (model lokal) di config.yaml.");
    }
    return make_error(ErrorCode::Validation,
                      "llm.premium_provider = \"" + llm.premium_provider + "\" tidak dikenal. Pilih manual atau none.");
}

}  // namespace tc
