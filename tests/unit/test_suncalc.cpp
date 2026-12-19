#include <cmath>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "services/SunCalc.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

SunTimes times(double lat, double lon, int y, int m, int d, double offset) {
    auto t = sun_times({lat, lon, y, m, d, offset});
    REQUIRE(t.has_value());
    return *t;
}

// Difference in minutes on a 24-hour clock (23:59 and 00:01 are 2 minutes apart).
double clock_diff(double a, double b) {
    const double d = std::fmod(std::abs(a - b), 1440.0);
    return std::min(d, 1440.0 - d);
}

}  // namespace

// Reference values from the USNO "Almanac for Computers" (1990) algorithm, an independent method
// with about 1–2 minutes accuracy (sunrise/sunset at 90.833°, civil twilight at 96°).
TEST_CASE("sun times match independent reference values", "[sun]") {
    struct Case {
        const char* place;
        double lat, lon;
        int y, m, d;
        double offset, rise, set, civil_start, civil_end;
    };
    const Case cases[] = {
        {"Jakarta", -6.2, 106.85, 2026, 7, 10, 7, 364.4, 1071.3, 342.0, 1093.7},
        {"Bromo", -7.94, 112.95, 2026, 12, 25, 7, 310.4, 1065.7, 287.5, 1088.5},
        {"Raja Ampat", -0.23, 130.52, 2026, 3, 20, 9, 382.4, 1108.9, 361.7, 1129.6},
        {"Oslo (midsummer)", 59.91, 10.75, 2026, 6, 21, 2, 233.6, 1363.7, 129.4, 27.9},
        {"Oslo (midwinter)", 59.91, 10.75, 2026, 12, 21, 1, 557.9, 912.0, 500.4, 969.5},
    };
    for (const auto& c : cases) {
        INFO(c.place);
        const auto t = times(c.lat, c.lon, c.y, c.m, c.d, c.offset);
        REQUIRE(t.sunrise_min.has_value());
        REQUIRE(t.sunset_min.has_value());
        REQUIRE(t.blue_morning.has_value());
        REQUIRE(t.blue_evening.has_value());
        CHECK(clock_diff(*t.sunrise_min, c.rise) < 2.0);
        CHECK(clock_diff(*t.sunset_min, c.set) < 2.0);
        CHECK(clock_diff(t.blue_morning->start_min, c.civil_start) < 2.0);
        CHECK(clock_diff(t.blue_evening->end_min, c.civil_end) < 2.0);
        // Solar noon halfway between sunrise and sunset.
        CHECK(std::abs(t.solar_noon_min - (*t.sunrise_min + *t.sunset_min) / 2.0) < 1.5);
    }
}

TEST_CASE("golden and blue hours are in order around sunrise and sunset", "[sun]") {
    const auto t = times(-7.94, 112.95, 2026, 8, 17, 7);
    REQUIRE(t.golden_morning.has_value());
    REQUIRE(t.golden_evening.has_value());
    CHECK(t.blue_morning->end_min == t.golden_morning->start_min);
    CHECK(t.golden_morning->start_min < *t.sunrise_min);
    CHECK(*t.sunrise_min < t.golden_morning->end_min);
    CHECK(t.golden_evening->start_min < *t.sunset_min);
    CHECK(*t.sunset_min < t.golden_evening->end_min);
    CHECK(t.golden_evening->end_min == t.blue_evening->start_min);
    // Near the equator the golden hour is short: well under an hour each side.
    CHECK(t.golden_morning->end_min - t.golden_morning->start_min < 60.0);
    CHECK(clock_text(*t.sunrise_min).size() == 5);
}

TEST_CASE("polar day and polar night have no sunrise or sunset", "[sun]") {
    const auto summer = times(69.65, 18.96, 2026, 6, 21, 2);
    CHECK_FALSE(summer.sunrise_min.has_value());
    CHECK_FALSE(summer.sunset_min.has_value());
    CHECK_FALSE(summer.blue_evening.has_value());
    const auto winter = times(69.65, 18.96, 2026, 12, 21, 1);
    CHECK_FALSE(winter.sunrise_min.has_value());
    CHECK(winter.blue_morning.has_value());  // still civil twilight around noon
}

TEST_CASE("sun query input is checked", "[sun]") {
    CHECK(sun_times({95, 0, 2026, 1, 1, 7}).error().code == ErrorCode::InvalidArgument);
    CHECK_THAT(sun_times({0, 200, 2026, 1, 1, 7}).error().message, ContainsSubstring("Bujur"));
    CHECK_THAT(sun_times({0, 0, 2026, 2, 30, 7}).error().message, ContainsSubstring("Tanggal"));
    CHECK_THAT(sun_times({0, 0, 2026, 1, 1, 15}).error().message, ContainsSubstring("Zona waktu"));
    SunQuery q;
    REQUIRE(set_query_date(q, "2026-08-17").has_value());
    CHECK((q.year == 2026 && q.month == 8 && q.day == 17));
    CHECK(set_query_date(q, "17-08-2026").error().code == ErrorCode::InvalidArgument);
    CHECK(set_query_date(q, "2026/08/17").error().code == ErrorCode::InvalidArgument);
    CHECK(clock_text(-30) == "23:30");
    CHECK(clock_text(1445) == "00:05");
    CHECK(clock_text(359.6) == "06:00");
}
