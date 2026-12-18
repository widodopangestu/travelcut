#pragma once

#include <filesystem>
#include <string_view>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/Migration.hpp"
#include "core/Models.hpp"
#include "core/Schema.hpp"

namespace tc {

struct DocumentContext {
    const SchemaRegistry* schemas = &SchemaRegistry::builtin();
    const Migrator* migrator = &Migrator::builtin();
};

// Loads a JSON document: parse -> migrate (old file backed up as <file>.v<N>.bak, migrated
// file saved) -> validate. `schemas` may be null to skip validation.
Result<nlohmann::json> load_json_document(const std::filesystem::path& path, std::string_view kind, int target_version,
                                          const DocumentContext& ctx = {});

// Validates (when a schema registry is given) and writes atomically.
Result<void> save_json_document(const std::filesystem::path& path, std::string_view kind,
                                const nlohmann::json& document, const DocumentContext& ctx = {});

template <class T>
Result<T> load_document(const std::filesystem::path& path, const DocumentContext& ctx = {}) {
    using Traits = models::DocumentTraits<T>;
    auto json = load_json_document(path, Traits::kind, Traits::version, ctx);
    if (!json) {
        return tl::unexpected(json.error());
    }
    try {
        return json->template get<T>();
    } catch (const nlohmann::json::exception& e) {
        return make_error(ErrorCode::Validation,
                          "Isi " + path.filename().string() + " tidak bisa dibaca. Pulihkan file dari backup.",
                          e.what());
    }
}

template <class T>
Result<void> save_document(const std::filesystem::path& path, const T& value, const DocumentContext& ctx = {}) {
    using Traits = models::DocumentTraits<T>;
    nlohmann::json json = value;
    json["schema_version"] = Traits::version;
    return save_json_document(path, Traits::kind, json, ctx);
}

}  // namespace tc
