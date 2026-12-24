#include "core/Migration.hpp"

#include "core/MusicCatalog.hpp"

namespace tc {

void Migrator::add_step(std::string kind, int from_version, Step step) {
    steps_[{std::move(kind), from_version}] = std::move(step);
}

const Migrator& Migrator::builtin() {
    static const Migrator migrator = [] {
        Migrator m;
        // Fase 11: free-text source -> fixed list (+ source_name), license fields added.
        m.add_step("music_library", 1, migrate_music_library_v1);
        return m;
    }();
    return migrator;
}

Result<int> read_schema_version(const nlohmann::json& document, std::string_view label) {
    if (!document.is_object() || !document.contains("schema_version") ||
        !document["schema_version"].is_number_integer() || document["schema_version"].get<int>() < 1) {
        return make_error(ErrorCode::Validation,
                          std::string(label) +
                              " tidak punya schema_version yang valid, jadi formatnya tidak bisa dikenali. "
                              "Pulihkan file dari backup.");
    }
    return document["schema_version"].get<int>();
}

Result<int> Migrator::migrate(std::string_view kind, nlohmann::json& document, int target_version) const {
    auto version = read_schema_version(document, kind);
    if (!version) {
        return tl::unexpected(version.error());
    }
    const int original = *version;
    if (original > target_version) {
        return make_error(ErrorCode::Unsupported,
                          "File " + std::string(kind) + " dibuat oleh versi TravelCut yang lebih baru (format versi " +
                              std::to_string(original) + "). Perbarui TravelCut ke versi terbaru untuk membukanya.");
    }
    for (int v = original; v < target_version; ++v) {
        const auto it = steps_.find({std::string(kind), v});
        if (it == steps_.end()) {
            return make_error(ErrorCode::Unsupported,
                              "File " + std::string(kind) + " versi " + std::to_string(v) +
                                  " tidak bisa diperbarui otomatis. Laporkan masalah ini dengan paket diagnosis.");
        }
        if (auto step = it->second(document); !step) {
            return tl::unexpected(step.error());
        }
        document["schema_version"] = v + 1;
    }
    return original;
}

}  // namespace tc
