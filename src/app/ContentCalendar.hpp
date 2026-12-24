#pragma once

#include <optional>
#include <string>

#include "core/Calendar.hpp"
#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"
#include "core/WorkTime.hpp"

namespace tc {

// The calendar of every project in work/ for one month (YYYY-MM; empty: the month of today).
Result<CalendarView> load_calendar(const Paths& paths, const CalendarConfig& config, const std::string& today,
                                   const std::string& month);

// Work time of every project, for the chart of hours per video.
WorkOverview load_work_overview(const Paths& paths, const CalendarConfig& config);

// ---- 3-monthly family review (<DATA>/data/reviews.json)

Result<models::ReviewList> load_reviews(const Paths& paths);

struct ReviewPeriod {
    std::string start;  // the day after the previous review, or the first project
    std::string end;    // today
    bool due{false};    // review_every_days have passed
    models::ReviewStats stats;
};
TC_DEFINE_JSON(ReviewPeriod, start, end, due, stats)

Result<ReviewPeriod> current_review_period(const Paths& paths, const CalendarConfig& config, const std::string& today);

struct ReviewAnswers {
    models::FunAnswer still_fun{models::FunAnswer::Yes};
    std::string keep;
    std::string change;
    std::string notes;
};

// Saves a review of the current period with its numbers; one review per day (saving again the
// same day replaces it).
Result<models::Review> save_review(const Paths& paths, const CalendarConfig& config, const ReviewAnswers& answers,
                                   const std::string& today);

}  // namespace tc
