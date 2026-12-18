#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"

namespace tc {

// Upgrades documents from an older schema_version, one version at a time.
// A step registered for (kind, N) turns a version-N document into a version-(N+1) one;
// the migrator updates schema_version itself.
class Migrator {
public:
    using Step = std::function<Result<void>(nlohmann::json&)>;

    void add_step(std::string kind, int from_version, Step step);

    // Migrations shipped with the program. Empty while every format is still at version 1.
    static const Migrator& builtin();

    // Result is the version the document had before migration.
    [[nodiscard]] Result<int> migrate(std::string_view kind, nlohmann::json& document, int target_version) const;

private:
    std::map<std::pair<std::string, int>, Step> steps_;
};

// Reads schema_version; errors in Indonesian when it is missing or not a positive integer.
Result<int> read_schema_version(const nlohmann::json& document, std::string_view label);

}  // namespace tc
