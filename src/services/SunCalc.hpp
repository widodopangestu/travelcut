#pragma once

#include <optional>
#include <string>

#include "core/Error.hpp"

namespace tc {

// A time window in local minutes after midnight (may be < 0 or >= 1440 near the date line).
struct SunWindow {
    double start_min{0.0};
    double end_min{0.0};
};

// Sun times for one date and place, from the NOAA solar calculator equations (offline).
// Times are local minutes after midnight for the given UTC offset. Events that do not happen on
// that day (polar day/night) are empty.
struct SunTimes {
    std::optional<double> sunrise_min;
    std::optional<double> sunset_min;
    double solar_noon_min{0.0};
    std::optional<SunWindow> golden_morning;  // sun elevation -4° .. +6°
    std::optional<SunWindow> golden_evening;
    std::optional<SunWindow> blue_morning;  // sun elevation -6° .. -4°
    std::optional<SunWindow> blue_evening;
};

struct SunQuery {
    double latitude{0.0};   // degrees, north positive
    double longitude{0.0};  // degrees, east positive
    int year{2000};
    int month{1};
    int day{1};
    double utc_offset_h{7.0};
};

// Sun times, or ErrorCode::InvalidArgument for coordinates or a date out of range.
Result<SunTimes> sun_times(const SunQuery& query);

// Parses "YYYY-MM-DD" into the query; InvalidArgument with an Indonesian message otherwise.
Result<void> set_query_date(SunQuery& query, const std::string& date);

// "05:42" (rounded to the minute, wrapped into 00:00–23:59).
std::string clock_text(double minutes);

}  // namespace tc
