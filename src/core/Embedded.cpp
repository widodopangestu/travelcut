#include "core/Embedded.hpp"

#include <algorithm>

namespace tc {

std::optional<std::string_view> find_embedded(std::span<const EmbeddedFile> files, std::string_view path) {
    const auto it = std::ranges::find(files, path, &EmbeddedFile::path);
    if (it == files.end()) {
        return std::nullopt;
    }
    return it->text();
}

}  // namespace tc
