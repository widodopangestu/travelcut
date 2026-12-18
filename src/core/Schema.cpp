#include "core/Schema.hpp"

#include <mutex>

#include <nlohmann/json-schema.hpp>

namespace tc {

namespace {

using nlohmann::json;
using nlohmann::json_schema::json_validator;

constexpr std::size_t kMaxReportedViolations = 5;

std::string schema_file_name(std::string_view kind) {
    return std::string(kind) + ".schema.json";
}

class CollectingErrorHandler : public nlohmann::json_schema::basic_error_handler {
public:
    void error(const json::json_pointer& ptr, const json& /*instance*/, const std::string& message) override {
        basic_error_handler::error(ptr, json{}, message);
        violations.push_back(SchemaViolation{ptr.to_string(), message});
    }
    std::vector<SchemaViolation> violations;
};

}  // namespace

struct SchemaRegistry::Impl {
    std::span<const EmbeddedFile> files;
    mutable std::mutex mutex;
    mutable std::map<std::string, std::unique_ptr<json_validator>, std::less<>> validators;

    // Resolves "$ref": "common.schema.json#/definitions/..." to another embedded schema.
    [[nodiscard]] json load_by_uri(const nlohmann::json_uri& uri) const {
        const std::string& path = uri.path();
        const auto slash = path.find_last_of('/');
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        if (auto text = find_embedded(files, name)) {
            return json::parse(*text);
        }
        throw std::invalid_argument("schema not found: " + path);
    }

    Result<json_validator*> validator_for(std::string_view kind) const {
        const std::lock_guard lock(mutex);
        if (auto it = validators.find(kind); it != validators.end()) {
            return it->second.get();
        }
        const auto text = find_embedded(files, schema_file_name(kind));
        if (!text) {
            return make_error(ErrorCode::Internal, "Schema untuk \"" + std::string(kind) + "\" tidak ditemukan.",
                              schema_file_name(kind));
        }
        try {
            auto validator = std::make_unique<json_validator>(
                [this](const nlohmann::json_uri& uri, json& value) { value = load_by_uri(uri); },
                nlohmann::json_schema::default_string_format_check);
            validator->set_root_schema(json::parse(*text));
            auto* raw = validator.get();
            validators.emplace(std::string(kind), std::move(validator));
            return raw;
        } catch (const std::exception& e) {
            return make_error(ErrorCode::Internal, "Schema untuk \"" + std::string(kind) + "\" rusak.", e.what());
        }
    }
};

SchemaRegistry::SchemaRegistry(std::span<const EmbeddedFile> schema_files) : impl_(std::make_unique<Impl>()) {
    impl_->files = schema_files;
}

SchemaRegistry::~SchemaRegistry() = default;

const SchemaRegistry& SchemaRegistry::builtin() {
    static const SchemaRegistry registry(embedded::schema_files());
    return registry;
}

bool SchemaRegistry::has(std::string_view kind) const {
    return find_embedded(impl_->files, schema_file_name(kind)).has_value();
}

Result<std::vector<SchemaViolation>> SchemaRegistry::violations(std::string_view kind, const json& document) const {
    auto validator = impl_->validator_for(kind);
    if (!validator) {
        return tl::unexpected(validator.error());
    }
    CollectingErrorHandler handler;
    try {
        (*validator)->validate(document, handler);
    } catch (const std::exception& e) {
        handler.violations.push_back(SchemaViolation{"", e.what()});
    }
    return std::move(handler.violations);
}

std::vector<SchemaViolation> schema_violations(const json& schema, const json& document) {
    CollectingErrorHandler handler;
    try {
        json_validator validator(nullptr, nlohmann::json_schema::default_string_format_check);
        validator.set_root_schema(schema);
        validator.validate(document, handler);
    } catch (const std::exception& e) {
        handler.violations.push_back(SchemaViolation{"", e.what()});
    }
    return std::move(handler.violations);
}

std::string describe_violations(const std::vector<SchemaViolation>& violations, std::size_t limit) {
    std::string detail;
    for (std::size_t i = 0; i < violations.size() && i < limit; ++i) {
        const auto& v = violations[i];
        detail += (v.pointer.empty() ? std::string("/") : v.pointer) + ": " + v.message + "\n";
    }
    if (violations.size() > limit) {
        detail += "... dan " + std::to_string(violations.size() - limit) + " masalah lain\n";
    }
    return detail;
}

Result<void> SchemaRegistry::validate(std::string_view kind, const json& document, std::string_view label) const {
    auto found = violations(kind, document);
    if (!found) {
        return tl::unexpected(found.error());
    }
    if (found->empty()) {
        return {};
    }
    const std::string detail = describe_violations(*found, kMaxReportedViolations);
    const auto& first = found->front();
    return make_error(ErrorCode::Validation,
                      "Isi " + std::string(label) + " tidak sesuai format yang diharapkan (bagian " +
                          (first.pointer.empty() ? std::string("utama") : first.pointer) +
                          "). Perbaiki bagian itu atau pulihkan file dari backup.",
                      detail);
}

}  // namespace tc
