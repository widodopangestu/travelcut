#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/Error.hpp"

namespace tc {

std::uint32_t crc32(std::string_view data);

// Minimal ZIP writer (stored, no compression). Enough for small diagnostic bundles without
// pulling in a compression library.
class ZipWriter {
public:
    void add(std::string name, std::string content);
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    [[nodiscard]] std::string bytes() const;
    [[nodiscard]] Result<void> write(const std::filesystem::path& path) const;

private:
    struct Entry {
        std::string name;
        std::string content;
    };
    std::vector<Entry> entries_;
};

}  // namespace tc
