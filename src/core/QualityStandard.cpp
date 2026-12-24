#include "core/QualityStandard.hpp"

#include "core/Config.hpp"
#include "core/Yaml.hpp"

namespace tc {

Result<QualityStandard> load_quality_standard(const std::filesystem::path& user_file, std::string_view format,
                                              std::span<const EmbeddedFile> defaults) {
    auto json = load_settings_json(user_file, "quality", "data/quality.yaml", kQualityVersion, defaults);
    if (!json) {
        return tl::unexpected(json.error());
    }
    if (const auto formats = json->find("formats"); formats != json->end() && formats->contains(format)) {
        deep_merge(*json, formats->at(std::string(format)));
    }
    return json->get<QualityStandard>();
}

Result<std::map<std::string, SafeZone>> load_safe_zones(const std::filesystem::path& user_file,
                                                        std::span<const EmbeddedFile> defaults) {
    auto json = load_settings_json(user_file, "safe_zones", "data/safe_zones.yaml", kSafeZonesVersion, defaults);
    if (!json) {
        return tl::unexpected(json.error());
    }
    return json->at("zones").get<std::map<std::string, SafeZone>>();
}

}  // namespace tc
