#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace tc {

// FNV-1a 64-bit as 16 hex digits: a fingerprint to notice changed inputs, not for security.
inline std::string fingerprint(std::string_view data) {
    constexpr std::uint64_t kOffset = 14695981039346656037ULL;
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    std::uint64_t hash = kOffset;
    for (const char c : data) {
        hash ^= static_cast<unsigned char>(c);
        hash *= kPrime;
    }
    return std::format("{:016x}", hash);
}

}  // namespace tc
