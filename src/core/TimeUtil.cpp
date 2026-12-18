#include "core/TimeUtil.hpp"

#include <format>

namespace tc {

std::string iso8601_utc(std::chrono::system_clock::time_point tp) {
    return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(tp));
}

std::string now_iso8601_utc() {
    return iso8601_utc(std::chrono::system_clock::now());
}

std::string today_utc() {
    return std::format("{:%F}", std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
}

}  // namespace tc
