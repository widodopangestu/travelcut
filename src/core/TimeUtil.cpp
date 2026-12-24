#include "core/TimeUtil.hpp"

#include <cctype>
#include <charconv>
#include <ctime>
#include <format>

namespace tc {

namespace {

bool parse_int(std::string_view text, std::size_t pos, std::size_t len, int& out) {
    if (pos + len > text.size()) {
        return false;
    }
    const auto* begin = text.data() + pos;  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const auto* end = begin + len;          // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    auto [ptr, ec] = std::from_chars(begin, end, out);
    return ec == std::errc{} && ptr == end;
}

}  // namespace

std::string iso8601_utc(std::chrono::system_clock::time_point tp) {
    return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(tp));
}

std::string now_iso8601_utc() {
    return iso8601_utc(std::chrono::system_clock::now());
}

std::chrono::system_clock::time_point to_system_time(std::filesystem::file_time_type t) {
#if defined(_LIBCPP_VERSION)
    const auto sys = std::chrono::file_clock::to_sys(t);
#else
    const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(t);
#endif
    return std::chrono::time_point_cast<std::chrono::system_clock::duration>(sys);
}

std::string today_utc() {
    return std::format("{:%F}", std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
}

std::string today_local() {
#if defined(_LIBCPP_VERSION)
    // Apple's libc++ has no time zone database (std::chrono::current_zone).
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
    if (localtime_r(&now, &local) == nullptr) {
        return today_utc();
    }
    constexpr int kTmYearBase = 1900;
    return std::format("{:04}-{:02}-{:02}", local.tm_year + kTmYearBase, local.tm_mon + 1, local.tm_mday);
#else
    try {
        const std::chrono::zoned_time local{std::chrono::current_zone(), std::chrono::system_clock::now()};
        return std::format("{:%F}", std::chrono::floor<std::chrono::days>(local.get_local_time()));
    } catch (const std::exception&) {
        return today_utc();  // no time zone database on this computer
    }
#endif
}

std::optional<std::string> normalize_timestamp(std::string_view text) {
    // YYYY-MM-DD[T ]HH:MM:SS[.fff][Z|+HHMM|+HH:MM]
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (text.size() < 19 || text[4] != '-' || text[7] != '-' || (text[10] != 'T' && text[10] != ' ') ||  // NOLINT
        text[13] != ':' || text[16] != ':' || !parse_int(text, 0, 4, year) || !parse_int(text, 5, 2, month) ||
        !parse_int(text, 8, 2, day) || !parse_int(text, 11, 2, hour) || !parse_int(text, 14, 2, minute) ||
        !parse_int(text, 17, 2, second)) {  // NOLINT(readability-magic-numbers)
        return std::nullopt;
    }
    std::size_t pos = 19;  // NOLINT(readability-magic-numbers)
    if (pos < text.size() && text[pos] == '.') {
        ++pos;
        while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos])) != 0) {
            ++pos;
        }
    }
    int offset_minutes = 0;
    if (pos < text.size()) {
        const char sign = text[pos];
        if (sign == 'Z' || sign == 'z') {
            ++pos;
        } else if (sign == '+' || sign == '-') {
            int oh = 0;
            int om = 0;
            if (!parse_int(text, pos + 1, 2, oh)) {
                return std::nullopt;
            }
            std::size_t mpos = pos + 3;
            if (mpos < text.size() && text[mpos] == ':') {
                ++mpos;
            }
            if (mpos < text.size()) {
                if (!parse_int(text, mpos, 2, om)) {
                    return std::nullopt;
                }
                mpos += 2;
            }
            offset_minutes = (sign == '-' ? -1 : 1) * (oh * 60 + om);  // NOLINT(readability-magic-numbers)
            pos = mpos;
        } else {
            return std::nullopt;
        }
    }
    if (pos != text.size()) {
        return std::nullopt;
    }
    const std::chrono::year_month_day ymd{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                          std::chrono::day{static_cast<unsigned>(day)}};
    if (!ymd.ok() || hour > 23 || minute > 59 || second > 60) {  // NOLINT(readability-magic-numbers)
        return std::nullopt;
    }
    if (year < 1980) {  // NOLINT(readability-magic-numbers) unset camera clocks report 1904/1970
        return std::nullopt;
    }
    const auto local = std::chrono::sys_days{ymd} + std::chrono::hours{hour} + std::chrono::minutes{minute} +
                       std::chrono::seconds{second};
    const auto utc = local - std::chrono::minutes{offset_minutes};
    return unix_to_timestamp(std::chrono::duration_cast<std::chrono::seconds>(utc.time_since_epoch()).count());
}

std::optional<std::int64_t> timestamp_to_unix(std::string_view text) {
    auto normalized = normalize_timestamp(text);
    if (!normalized) {
        return std::nullopt;
    }
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    parse_int(*normalized, 0, 4, year);
    parse_int(*normalized, 5, 2, month);
    parse_int(*normalized, 8, 2, day);
    parse_int(*normalized, 11, 2, hour);
    parse_int(*normalized, 14, 2, minute);
    parse_int(*normalized, 17, 2, second);  // NOLINT(readability-magic-numbers)
    const std::chrono::year_month_day ymd{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                          std::chrono::day{static_cast<unsigned>(day)}};
    const auto t = std::chrono::sys_days{ymd} + std::chrono::hours{hour} + std::chrono::minutes{minute} +
                   std::chrono::seconds{second};
    return std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

std::string unix_to_timestamp(std::int64_t seconds) {
    const std::chrono::sys_seconds t{std::chrono::seconds{seconds}};
    return std::format("{:%Y-%m-%dT%H:%M:%S}Z", t);
}

}  // namespace tc
