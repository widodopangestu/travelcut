#include "core/Document.hpp"

#include <system_error>

#include "core/JsonFile.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

// <file>.v<N>.bak, or <file>.v<N>.<k>.bak when that already exists.
fs::path backup_path(const fs::path& path, int version) {
    fs::path candidate = path;
    candidate += ".v" + std::to_string(version) + ".bak";
    for (int k = 1; fs::exists(candidate); ++k) {
        candidate = path;
        candidate += ".v" + std::to_string(version) + "." + std::to_string(k) + ".bak";
    }
    return candidate;
}

}  // namespace

Result<nlohmann::json> load_json_document(const fs::path& path, std::string_view kind, int target_version,
                                          const DocumentContext& ctx) {
    auto json = read_json_file(path);
    if (!json) {
        return tl::unexpected(json.error());
    }
    const std::string label = path.filename().string();
    auto original_version = read_schema_version(*json, label);
    if (!original_version) {
        return tl::unexpected(original_version.error());
    }
    if (*original_version != target_version) {
        nlohmann::json migrated = *json;
        auto migration = ctx.migrator->migrate(kind, migrated, target_version);
        if (!migration) {
            return tl::unexpected(migration.error());
        }
        if (ctx.schemas != nullptr) {
            if (auto valid = ctx.schemas->validate(kind, migrated, label); !valid) {
                return tl::unexpected(valid.error());
            }
        }
        std::error_code ec;
        fs::copy_file(path, backup_path(path, *original_version), ec);
        if (ec) {
            return make_error(ErrorCode::Io,
                              "Backup " + label +
                                  " sebelum diperbarui gagal dibuat, jadi file tidak diubah. "
                                  "Periksa izin folder dan ruang disk.",
                              ec.message());
        }
        if (auto saved = write_json_file_atomic(path, migrated); !saved) {
            return tl::unexpected(saved.error());
        }
        return migrated;
    }
    if (ctx.schemas != nullptr) {
        if (auto valid = ctx.schemas->validate(kind, *json, label); !valid) {
            return tl::unexpected(valid.error());
        }
    }
    return json;
}

Result<void> save_json_document(const fs::path& path, std::string_view kind, const nlohmann::json& document,
                                const DocumentContext& ctx) {
    if (ctx.schemas != nullptr) {
        if (auto valid = ctx.schemas->validate(kind, document, path.filename().string()); !valid) {
            return tl::unexpected(valid.error());
        }
    }
    return write_json_file_atomic(path, document);
}

}  // namespace tc
