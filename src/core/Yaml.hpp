#pragma once

#include <string_view>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"

namespace tc {

// Parses YAML into JSON so YAML files can be validated with the same JSON schemas.
// Plain scalars become null/bool/int/float when they look like one; quoted scalars stay strings.
Result<nlohmann::json> yaml_to_json(std::string_view yaml_text, std::string_view label);

// Writes JSON as block-style YAML (strings that would read back as another type are quoted).
std::string json_to_yaml(const nlohmann::json& value);

// Recursively merges `overlay` into `base`: objects merge key by key, everything else replaces.
void deep_merge(nlohmann::json& base, const nlohmann::json& overlay);

}  // namespace tc
