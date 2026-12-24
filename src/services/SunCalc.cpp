#include "services/SunCalc.hpp"

#include <chrono>
#include <cmath>
#include <format>
#include <numbers>

namespace tc {

namespace {

constexpr double kDeg = std::numbers::pi / 180.0;
constexpr double kMinutesPerDay = 1440.0;
constexpr double kSunriseElevation = -0.833;  // refraction and the sun's radius
constexpr double kBlueStart = -6.0;
constexpr double kGoldenStart = -4.0;
constexpr double kGoldenEnd = 6.0;
constexpr int kIterations = 3;

double julian_day(int year, int month, int day) {
    if (month <= 2) {
        year -= 1;
        month += 12;
    }
    const int a = year / 100;
    const int b = 2 - a + a / 4;
    return std::floor(365.25 * (year + 4716)) + std::floor(30.6001 * (month + 1)) + day + b - 1524.5;
}

struct SolarPosition {
    double declination_rad{0.0};
    double equation_of_time_min{0.0};
};

// NOAA solar calculator: sun declination and equation of time at Julian century t.
SolarPosition solar_position(double t) {
    const double l0 = std::fmod(280.46646 + t * (36000.76983 + t * 0.0003032), 360.0);
    const double m = 357.52911 + t * (35999.05029 - 0.0001537 * t);
    const double e = 0.016708634 - t * (0.000042037 + 0.0000001267 * t);
    const double c = std::sin(m * kDeg) * (1.914602 - t * (0.004817 + 0.000014 * t)) +
                     std::sin(2 * m * kDeg) * (0.019993 - 0.000101 * t) + std::sin(3 * m * kDeg) * 0.000289;
    const double omega = 125.04 - 1934.136 * t;
    const double lambda = l0 + c - 0.00569 - 0.00478 * std::sin(omega * kDeg);
    const double eps0 = 23.0 + (26.0 + (21.448 - t * (46.815 + t * (0.00059 - t * 0.001813))) / 60.0) / 60.0;
    const double eps = eps0 + 0.00256 * std::cos(omega * kDeg);
    const double decl = std::asin(std::sin(eps * kDeg) * std::sin(lambda * kDeg));
    const double y = std::pow(std::tan(eps * kDeg / 2.0), 2);
    const double eot = y * std::sin(2 * l0 * kDeg) - 2 * e * std::sin(m * kDeg) +
                       4 * e * y * std::sin(m * kDeg) * std::cos(2 * l0 * kDeg) -
                       0.5 * y * y * std::sin(4 * l0 * kDeg) - 1.25 * e * e * std::sin(2 * m * kDeg);
    return {decl, 4.0 * eot / kDeg};
}

double century(double jd, double utc_minutes) {
    return (jd + utc_minutes / kMinutesPerDay - 2451545.0) / 36525.0;
}

// UTC minutes of solar noon on day jd.
double solar_noon_utc(double jd, double longitude) {
    double noon = 720.0 - 4.0 * longitude;
    for (int i = 0; i < kIterations; ++i) {
        noon = 720.0 - 4.0 * longitude - solar_position(century(jd, noon)).equation_of_time_min;
    }
    return noon;
}

// UTC minutes when the sun crosses `elevation` (morning: rising, else setting); empty when it
// never does that day.
std::optional<double> crossing_utc(double jd, double latitude, double longitude, double elevation, bool morning) {
    double when = solar_noon_utc(jd, longitude);
    for (int i = 0; i < kIterations; ++i) {
        const auto pos = solar_position(century(jd, when));
        const double lat = latitude * kDeg;
        const double cos_ha = (std::sin(elevation * kDeg) - std::sin(lat) * std::sin(pos.declination_rad)) /
                              (std::cos(lat) * std::cos(pos.declination_rad));
        if (cos_ha < -1.0 || cos_ha > 1.0) {
            return std::nullopt;
        }
        const double ha = std::acos(cos_ha) / kDeg;
        const double noon = 720.0 - 4.0 * longitude - pos.equation_of_time_min;
        when = morning ? noon - 4.0 * ha : noon + 4.0 * ha;
    }
    return when;
}

std::optional<SunWindow> window(const std::optional<double>& a, const std::optional<double>& b) {
    if (!a || !b) {
        return std::nullopt;
    }
    return SunWindow{std::min(*a, *b), std::max(*a, *b)};
}

}  // namespace

Result<SunTimes> sun_times(const SunQuery& q) {
    if (!std::isfinite(q.latitude) || std::abs(q.latitude) > 90.0) {
        return make_error(ErrorCode::InvalidArgument, "Lintang harus antara -90 dan 90 derajat.");
    }
    if (!std::isfinite(q.longitude) || std::abs(q.longitude) > 180.0) {
        return make_error(ErrorCode::InvalidArgument, "Bujur harus antara -180 dan 180 derajat.");
    }
    if (!std::isfinite(q.utc_offset_h) || q.utc_offset_h < -12.0 || q.utc_offset_h > 14.0) {
        return make_error(ErrorCode::InvalidArgument, "Zona waktu harus antara UTC-12 dan UTC+14.");
    }
    const std::chrono::year_month_day ymd{std::chrono::year{q.year}, std::chrono::month{static_cast<unsigned>(q.month)},
                                          std::chrono::day{static_cast<unsigned>(q.day)}};
    if (!ymd.ok() || q.year < 1901 || q.year > 2099) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal tidak valid (tahun 1901–2099).");
    }
    // NOAA works in UTC minutes after UTC midnight of the date; local = UTC + offset. Events of a
    // local day east of Greenwich fall partly on the previous UTC day: negative UTC minutes.
    const double jd = julian_day(q.year, q.month, q.day);
    const double offset_min = q.utc_offset_h * 60.0;
    const auto at = [&](double elevation, bool morning) -> std::optional<double> {
        const auto utc = crossing_utc(jd, q.latitude, q.longitude, elevation, morning);
        if (!utc) {
            return std::nullopt;
        }
        return *utc + offset_min;
    };
    SunTimes out;
    out.solar_noon_min = solar_noon_utc(jd, q.longitude) + offset_min;
    out.sunrise_min = at(kSunriseElevation, true);
    out.sunset_min = at(kSunriseElevation, false);
    out.golden_morning = window(at(kGoldenStart, true), at(kGoldenEnd, true));
    out.golden_evening = window(at(kGoldenEnd, false), at(kGoldenStart, false));
    out.blue_morning = window(at(kBlueStart, true), at(kGoldenStart, true));
    out.blue_evening = window(at(kGoldenStart, false), at(kBlueStart, false));
    return out;
}

Result<void> set_query_date(SunQuery& query, const std::string& date) {
    // Exactly YYYY-MM-DD: digits everywhere except the two dashes.
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    bool ok = date.size() == 10 && date[4] == '-' && date[7] == '-';
    for (std::size_t i = 0; ok && i < date.size(); ++i) {
        ok = i == 4 || i == 7 || digit(date[i]);
    }
    if (!ok) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal \"" + date + "\" harus berformat TTTT-BB-HH.");
    }
    query.year = std::stoi(date.substr(0, 4));
    query.month = std::stoi(date.substr(5, 2));
    query.day = std::stoi(date.substr(8, 2));
    return {};
}

std::string clock_text(double minutes) {
    auto total = std::lround(minutes);
    total = ((total % 1440) + 1440) % 1440;
    return std::format("{:02}:{:02}", total / 60, total % 60);
}

}  // namespace tc
