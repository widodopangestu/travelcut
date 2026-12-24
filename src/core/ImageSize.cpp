#include "core/ImageSize.hpp"

#include <array>
#include <cstdint>
#include <fstream>
#include <string_view>

namespace tc {

std::optional<std::pair<int, int>> png_size(const std::filesystem::path& file) {
    constexpr std::size_t kHeader = 24;  // signature (8) + IHDR length (4) + "IHDR" (4) + width + height
    std::array<char, kHeader> h{};
    std::ifstream in(file, std::ios::binary);
    if (!in.read(h.data(), h.size())) {
        return std::nullopt;
    }
    const std::string_view bytes(h.data(), h.size());
    if (!bytes.starts_with("\x89PNG\r\n\x1a\n") || bytes.substr(12, 4) != "IHDR") {  // NOLINT
        return std::nullopt;
    }
    const auto be32 = [&bytes](std::size_t at) {
        std::uint32_t v = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            v = (v << 8U) | static_cast<unsigned char>(bytes[at + i]);  // NOLINT(readability-magic-numbers)
        }
        return static_cast<int>(v);
    };
    return std::pair{be32(16), be32(20)};  // NOLINT(readability-magic-numbers)
}

}  // namespace tc
