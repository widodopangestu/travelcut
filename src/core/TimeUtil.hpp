#pragma once

#include <chrono>
#include <string>

namespace tc {

// ISO-8601 UTC timestamp with second precision, e.g. "2026-12-18T05:00:40Z".
std::string iso8601_utc(std::chrono::system_clock::time_point tp);
std::string now_iso8601_utc();

// Calendar date in UTC, e.g. "2026-12-18".
std::string today_utc();

}  // namespace tc
