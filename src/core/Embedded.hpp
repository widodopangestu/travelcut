#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace tc {

// A text file compiled into the binary (see cmake/EmbedFiles.cmake).
struct EmbeddedFile {
    std::string_view path;  // relative, forward slashes
    std::span<const unsigned char> data;

    [[nodiscard]] std::string_view text() const {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        return {reinterpret_cast<const char*>(data.data()), data.size()};
    }
};

namespace embedded {
// Contents of defaults/, copied 1:1 into <DATA> on first run.
std::span<const EmbeddedFile> defaults_files();
// Contents of schemas/, the JSON schemas for every JSON/YAML file.
std::span<const EmbeddedFile> schema_files();
// Contents of prompts/, the LLM prompts (prompts/*.md).
std::span<const EmbeddedFile> prompt_files();
}  // namespace embedded

std::optional<std::string_view> find_embedded(std::span<const EmbeddedFile> files, std::string_view path);

}  // namespace tc
