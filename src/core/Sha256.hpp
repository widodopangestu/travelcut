#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "core/Error.hpp"

namespace tc {

// SHA-256 (FIPS 180-4), streaming. Small and dependency-free, for backup checksums.
class Sha256 {
public:
    Sha256();
    void update(std::span<const std::uint8_t> data);
    void update(std::string_view data);
    // Lower-case hex digest; the object must not be updated afterwards.
    std::string hex();

private:
    void block(const std::uint8_t* p);

    std::array<std::uint32_t, 8> h_{};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_{0};
    std::uint64_t length_{0};
};

std::string sha256_hex(std::string_view data);
Result<std::string> sha256_file(const std::filesystem::path& file);

}  // namespace tc
