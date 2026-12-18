#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"

namespace tc {

Result<std::string> read_text_file(const std::filesystem::path& path);

// Writes to a temporary file next to `path` and renames it, so a crash never leaves a
// half-written file behind.
Result<void> write_text_file_atomic(const std::filesystem::path& path, std::string_view text);

Result<nlohmann::json> read_json_file(const std::filesystem::path& path);
Result<void> write_json_file_atomic(const std::filesystem::path& path, const nlohmann::json& value);

}  // namespace tc
