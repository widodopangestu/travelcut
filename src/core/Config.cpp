#include "core/Config.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <string_view>
#include <system_error>

#include "core/JsonFile.hpp"
#include "core/Migration.hpp"
#include "core/Schema.hpp"
#include "core/Yaml.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::string_view kOllamaPrefix = "ollama:";

// Tasks that send pictures: only local vision models may get them, never Claude.
constexpr std::array<std::string_view, 1> kImageTasks = {"vision_keyframe"};

bool is_ollama_route(const std::string& route) {
    return route.starts_with(kOllamaPrefix) && route.size() > kOllamaPrefix.size();
}

}  // namespace

Result<void> validate_llm_config(const LlmConfig& llm) {
    for (const auto& [task, route] : llm.routing) {
        if (route == "premium") {
            if (std::ranges::find(kImageTasks, task) != kImageTasks.end()) {
                return make_error(ErrorCode::Validation,
                                  "llm.routing." + task +
                                      " mengirim gambar dan tidak boleh diarahkan ke premium (Claude hanya menerima "
                                      "ringkasan teks). Pilih model vision lokal, misalnya ollama:qwen2.5vl:7b.");
            }
        } else if (!is_ollama_route(route)) {
            return make_error(ErrorCode::Validation,
                              std::format("llm.routing.{} = \"{}\" tidak dikenal. Tulis premium atau seperti "
                                          "ollama:qwen2.5:7b.",
                                          task, route));
        }
    }
    if (!is_ollama_route(llm.fallback)) {
        return make_error(ErrorCode::Validation,
                          "llm.fallback = \"" + llm.fallback + "\" harus model lokal, misalnya ollama:qwen2.5:7b.");
    }
    return {};
}

std::vector<std::string> Config::ollama_models() const {
    std::set<std::string> models;
    const auto add = [&models](const std::string& target) {
        if (target.starts_with(kOllamaPrefix)) {
            models.insert(target.substr(kOllamaPrefix.size()));
        }
    };
    for (const auto& [task, target] : llm.routing) {
        add(target);
    }
    add(llm.fallback);
    return {models.begin(), models.end()};
}

Result<nlohmann::json> load_settings_json(const fs::path& user_file, std::string_view kind,
                                          std::string_view default_file_name, int current_version,
                                          std::span<const EmbeddedFile> defaults) {
    const auto default_text = find_embedded(defaults, default_file_name);
    if (!default_text) {
        return make_error(ErrorCode::Internal, "Pengaturan bawaan " + std::string(default_file_name) + " tidak ada.");
    }
    auto merged = yaml_to_json(*default_text, default_file_name);
    if (!merged) {
        return tl::unexpected(merged.error());
    }

    const std::string label = user_file.filename().string();
    std::error_code ec;
    if (fs::exists(user_file, ec)) {
        auto text = read_text_file(user_file);
        if (!text) {
            return tl::unexpected(text.error());
        }
        auto user = yaml_to_json(*text, user_file.string());
        if (!user) {
            return tl::unexpected(user.error());
        }
        if (!user->is_object()) {
            return make_error(ErrorCode::Validation,
                              user_file.string() + " harus berisi daftar pengaturan (kunci: nilai).");
        }
        if (user->contains("schema_version")) {
            // Older user files are upgraded in memory; the file on disk keeps the user's comments.
            if (auto migrated = Migrator::builtin().migrate(kind, *user, current_version); !migrated) {
                return tl::unexpected(migrated.error());
            }
        }
        deep_merge(*merged, *user);
    }
    (*merged)["schema_version"] = current_version;

    if (auto valid = SchemaRegistry::builtin().validate(kind, *merged, label); !valid) {
        return tl::unexpected(valid.error());
    }
    return merged;
}

Result<Config> load_config(const fs::path& user_file, std::span<const EmbeddedFile> defaults) {
    auto json = load_settings_json(user_file, "config", "config.yaml", kConfigVersion, defaults);
    if (!json) {
        return tl::unexpected(json.error());
    }
    auto config = json->get<Config>();
    if (auto valid = validate_llm_config(config.llm); !valid) {
        auto error = valid.error();
        error.message = user_file.filename().string() + ": " + error.message;
        return tl::unexpected(error);
    }
    return config;
}

Result<Style> load_style(const fs::path& user_file, std::span<const EmbeddedFile> defaults) {
    auto json = load_settings_json(user_file, "style", "style.yaml", kStyleVersion, defaults);
    if (!json) {
        return tl::unexpected(json.error());
    }
    return json->get<Style>();
}

}  // namespace tc
