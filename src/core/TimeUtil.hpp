#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace tc {

// ISO-8601 UTC timestamp with second precision, e.g. "2026-12-18T05:00:40Z".
std::string iso8601_utc(std::chrono::system_clock::time_point tp);
std::string now_iso8601_utc();

// File modification time as system time (Apple's libc++ has no std::chrono::clock_cast).
std::chrono::system_clock::time_point to_system_time(std::filesystem::file_time_type t);

// Calendar date in UTC, e.g. "2026-12-18".
std::string today_utc();
// Calendar date in the computer's time zone (UTC if the zone is unknown).
std::string today_local();

// Normalises camera timestamps ("2024-07-01T09:15:22+0700", "2024-07-01 02:15:22",
// "2024-07-01T02:15:22.000000Z") to "YYYY-MM-DDTHH:MM:SSZ" (UTC). Timestamps without a zone
// are taken as UTC; per-device clock offsets correct them later. Years before 1980 (unset
// camera clocks) are rejected.
std::optional<std::string> normalize_timestamp(std::string_view text);

// Seconds since the Unix epoch for any timestamp accepted by normalize_timestamp().
std::optional<std::int64_t> timestamp_to_unix(std::string_view text);
std::string unix_to_timestamp(std::int64_t seconds);

}  // namespace tc
