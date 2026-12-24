#include "services/llm/ManualProvider.hpp"

#include <cctype>
#include <format>
#include <map>
#include <utility>

#include "core/JsonFile.hpp"
#include "core/Prompt.hpp"
#include "core/Sha256.hpp"
#include "core/TimeUtil.hpp"
#include "services/llm/ManualTasks.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::size_t kHashLength = 16;
constexpr int kMaxExampleDepth = 6;

}  // namespace

std::string manual_task_key(const LlmRequest& request) {
    std::string key = request.task;
    if (!request.scope.empty()) {
        key += "-" + request.scope;
    }
    std::string out;
    for (const char c : key) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) != 0) {
            out += static_cast<char>(std::tolower(u));
        } else if (c == '_' || c == '-') {
            out += c;
        } else {
            out += '-';
        }
    }
    return out;
}

std::string manual_request_hash(const LlmRequest& hidden) {
    const std::string text = hidden.prompt + "\n" + std::to_string(hidden.prompt_version) + "\n" + hidden.system +
                             "\n" + hidden.user + "\n" + hidden.schema.dump();
    return sha256_hex(text).substr(0, kHashLength);
}

nlohmann::json schema_example_at(const nlohmann::json& schema, int depth) {
    if (!schema.is_object() || depth > kMaxExampleDepth) {
        return nullptr;
    }
    if (schema.contains("enum") && schema.at("enum").is_array() && !schema.at("enum").empty()) {
        return schema.at("enum").front();
    }
    if (schema.contains("const")) {
        return schema.at("const");
    }
    std::string type;
    if (schema.contains("type")) {
        const auto& t = schema.at("type");
        if (t.is_array() && !t.empty()) {
            type = t.front().get<std::string>();
        } else if (t.is_string()) {
            type = t.get<std::string>();
        }
    } else if (schema.contains("properties")) {
        type = "object";
    } else if (schema.contains("items")) {
        type = "array";
    }
    if (type == "object") {
        nlohmann::json out = nlohmann::json::object();
        if (schema.contains("properties")) {
            for (const auto& [name, sub] : schema.at("properties").items()) {
                out[name] = schema_example_at(sub, depth + 1);
            }
        }
        return out;
    }
    if (type == "array") {
        nlohmann::json out = nlohmann::json::array();
        if (schema.contains("items")) {
            out.push_back(schema_example_at(schema.at("items"), depth + 1));
        }
        return out;
    }
    if (type == "string") {
        return "…";
    }
    if (type == "integer") {
        return schema.value("minimum", 0);
    }
    if (type == "number") {
        return schema.value("minimum", 0.0);
    }
    if (type == "boolean") {
        return false;
    }
    return nullptr;
}

nlohmann::json schema_example(const nlohmann::json& schema) {
    return schema_example_at(schema, 0);
}

Result<std::string> manual_prompt_package(const LlmRequest& hidden) {
    auto wrapper = load_prompt("manual_package");
    if (!wrapper) {
        return tl::unexpected(wrapper.error());
    }
    const std::map<std::string, std::string> values{{"system", hidden.system},
                                                    {"user", hidden.user},
                                                    {"schema", hidden.schema.dump(2)},
                                                    {"example", schema_example(hidden.schema).dump(2)}};
    auto system = fill_template(wrapper->system, values);
    auto user = fill_template(wrapper->user, values);
    if (!system) {
        return tl::unexpected(system.error());
    }
    if (!user) {
        return tl::unexpected(user.error());
    }
    return system->empty() ? *user : *system + "\n\n" + *user;
}

ManualProvider::ManualProvider(const Paths& paths, std::string project, Anonymizer anonymizer, FallbackFactory fallback)
    : paths_(paths), project_(std::move(project)), anonymizer_(std::move(anonymizer)), fallback_(std::move(fallback)) {}

Result<LlmResponse> ManualProvider::complete_json(const LlmRequest& request, std::stop_token stop) {
    const auto key = manual_task_key(request);
    if (auto valid = validate_task_name(key); !valid) {
        return tl::unexpected(valid.error());
    }
    if (!request.images_base64.empty()) {
        return make_error(ErrorCode::Validation,
                          "Tugas " + request.task +
                              " mengirim gambar dan tidak bisa dikerjakan lewat Claude. Arahkan llm.routing." +
                              request.task + " ke model lokal di config.yaml.");
    }
    const auto dir = manual_dir(paths_, project_);
    std::error_code ec;
    if (fs::exists(dir / (key + ".skipped"), ec)) {
        if (!fallback_) {
            return make_error(ErrorCode::Validation, "Model cadangan (llm.fallback) belum diatur di config.yaml.");
        }
        auto fallback = fallback_();
        if (!fallback) {
            return tl::unexpected(fallback.error());
        }
        return (*fallback)->complete_json(request, std::move(stop));
    }

    LlmRequest hidden = request;
    hidden.system = anonymizer_.hide(request.system);
    hidden.user = anonymizer_.hide(request.user);
    hidden.problems = anonymizer_.hide(request.problems);
    const auto hash = manual_request_hash(hidden);
    const models::GeneratedBy by{"manual", "claude (tempel manual)", request.prompt, request.prompt_version};

    if (auto answer = read_json_file(dir / "answers" / (hash + ".json"))) {
        return LlmResponse{anonymizer_.reveal(*answer), by};
    }

    fs::create_directories(dir, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "Folder " + dir.string() + " tidak bisa dibuat.", ec.message());
    }
    const ManualRequest meta{
        1, request.task, key, request.prompt, request.prompt_version, hash, now_iso8601_utc(), hidden.problems};
    if (auto saved = write_json_file_atomic(dir / (key + ".request.json"), nlohmann::json(meta)); !saved) {
        return tl::unexpected(saved.error());
    }
    if (auto saved = write_json_file_atomic(dir / (key + ".schema.json"), hidden.schema); !saved) {
        return tl::unexpected(saved.error());
    }
    auto package = manual_prompt_package(hidden);
    if (!package) {
        return tl::unexpected(package.error());
    }
    if (auto saved = write_text_file_atomic(dir / (key + ".prompt.md"), *package); !saved) {
        return tl::unexpected(saved.error());
    }
    fs::remove(dir / (key + ".answer.json"), ec);  // belongs to an earlier request
    return make_error(
        ErrorCode::AwaitingAnswer,
        std::format("{} untuk tugas {}. Buka halaman Pipeline proyek ini, salin "
                    "paket prompt ke chat Claude, lalu tempel jawabannya. Atau lewat terminal: "
                    "travelcut answer {} {} jawaban.txt",
                    request.problems.empty() ? "Menunggu jawaban Claude" : "Menunggu perbaikan jawaban Claude", key,
                    project_, key),
        (dir / (key + ".prompt.md")).string());
}

}  // namespace tc
