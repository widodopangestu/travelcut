#include "app/ContentCalendar.hpp"

#include <algorithm>

#include "app/Projects.hpp"
#include "core/Document.hpp"
#include "core/TimeUtil.hpp"

namespace tc {

namespace {

using std::chrono::days;
using std::chrono::sys_days;

constexpr double kMinutesPerHour = 60.0;
constexpr std::size_t kMaxReviewText = 2000;
constexpr std::size_t kMaxReviewNotes = 4000;

double round1(double v) {
    constexpr double kTenth = 10.0;
    return std::round(v * kTenth) / kTenth;
}

std::optional<std::string> last_review_date(const models::ReviewList& list) {
    std::optional<std::string> last;
    for (const auto& r : list.reviews) {
        if (!last || r.period_end > *last) {
            last = r.period_end;
        }
    }
    return last;
}

models::ReviewStats period_stats(const Paths& paths, const CalendarConfig& config,
                                 const std::vector<models::Project>& projects, sys_days start, sys_days end,
                                 sys_days today) {
    models::ReviewStats stats;
    const auto in_period = [&](const std::optional<std::string>& date) {
        const auto d = date ? parse_day(*date) : std::nullopt;
        return d && *d >= start && *d <= end;
    };
    double published_minutes = 0.0;
    int published_with_time = 0;
    double manual_minutes = 0.0;
    for (const auto& p : projects) {
        auto log = load_work_log(paths, p.id);
        if (log) {
            for (const auto& m : log->manual) {
                if (in_period(m.date)) {
                    manual_minutes += m.minutes;
                }
            }
        }
        if (in_period(p.trip_start)) {
            ++(p.trip_type == models::TripType::Casual ? stats.trips_casual : stats.trips_full);
        }
        if (p.status == models::ProjectStatus::Published && in_period(p.upload_date)) {
            ++stats.published;
            if (log) {
                const auto summary = summarize_work(p, *log);
                if (summary.manual_min > 0.0) {
                    published_minutes += summary.manual_min;
                    ++published_with_time;
                }
            }
        }
    }
    stats.manual_hours = round1(manual_minutes / kMinutesPerHour);
    if (published_with_time > 0) {
        stats.avg_hours_per_video = round1(published_minutes / kMinutesPerHour / published_with_time);
    }
    for (const auto& slot : upload_slots(config, projects, start, std::min(end, today), today)) {
        ++stats.slots_total;
        if (slot.state == "terpenuhi" || slot.state == "terisi") {
            ++stats.slots_met;
        }
    }
    return stats;
}

}  // namespace

Result<CalendarView> load_calendar(const Paths& paths, const CalendarConfig& config, const std::string& today,
                                   const std::string& month) {
    CalendarInput input;
    input.projects = list_projects(paths);
    input.today = today;
    input.month = month;
    input.config = config;
    auto reviews = load_reviews(paths);
    if (!reviews) {
        return tl::unexpected(reviews.error());
    }
    input.last_review = last_review_date(*reviews);
    return build_calendar(input);
}

WorkOverview load_work_overview(const Paths& paths, const CalendarConfig& config) {
    std::vector<WorkSummary> videos;
    for (const auto& p : list_projects(paths)) {
        auto log = load_work_log(paths, p.id);
        videos.push_back(summarize_work(p, log ? *log : models::WorkLog{}));
    }
    return work_overview(std::move(videos), config.target_hours_per_video);
}

Result<models::ReviewList> load_reviews(const Paths& paths) {
    auto loaded = load_document<models::ReviewList>(paths.reviews_file());
    if (!loaded && loaded.error().code == ErrorCode::NotFound) {
        return models::ReviewList{};
    }
    return loaded;
}

Result<ReviewPeriod> current_review_period(const Paths& paths, const CalendarConfig& config, const std::string& today) {
    const auto now = parse_day(today);
    if (!now) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal hari ini \"" + today + "\" tidak valid.");
    }
    auto reviews = load_reviews(paths);
    if (!reviews) {
        return tl::unexpected(reviews.error());
    }
    const auto projects = list_projects(paths);
    std::optional<sys_days> start;
    bool reviewed = false;
    if (const auto last = last_review_date(*reviews); last && parse_day(*last)) {
        start = parse_day(*last).value_or(*now) + days(1);
        reviewed = true;
    } else {
        for (const auto& p : projects) {
            if (const auto made = parse_day(std::string_view(p.created_at).substr(0, 10));  // NOLINT
                made && (!start || *made < *start)) {
                start = made;
            }
        }
    }
    if (!start || *start > *now) {
        start = std::min(*now, start.value_or(*now));
    }
    ReviewPeriod period;
    period.start = day_text(*start);
    period.end = today;
    const auto since = *now - *start + days(reviewed ? 1 : 0);
    period.due = since >= days(config.review_every_days);
    period.stats = period_stats(paths, config, projects, *start, *now, *now);
    return period;
}

Result<models::Review> save_review(const Paths& paths, const CalendarConfig& config, const ReviewAnswers& answers,
                                   const std::string& today) {
    if (answers.keep.size() > kMaxReviewText || answers.change.size() > kMaxReviewText ||
        answers.notes.size() > kMaxReviewNotes) {
        return make_error(ErrorCode::InvalidArgument,
                          "Catatan evaluasi terlalu panjang. Ringkas jadi beberapa kalimat saja.");
    }
    const auto end_day = parse_day(today);
    if (!end_day) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal hari ini \"" + today + "\" tidak valid.");
    }
    auto period = current_review_period(paths, config, today);
    if (!period) {
        return tl::unexpected(period.error());
    }
    auto list = load_reviews(paths);
    if (!list) {
        return tl::unexpected(list.error());
    }
    models::Review review;
    review.id = "evaluasi-" + today;
    review.created_at = now_iso8601_utc();
    review.period_start = period->start;
    review.period_end = today;
    review.still_fun = answers.still_fun;
    review.keep = answers.keep;
    review.change = answers.change;
    review.notes = answers.notes;
    review.stats = period->stats;
    if (auto same = std::ranges::find(list->reviews, review.id, &models::Review::id); same != list->reviews.end()) {
        // Saving twice on one day replaces the answer but keeps the period it covered.
        review.period_start = same->period_start;
        review.stats = period_stats(paths, config, list_projects(paths),
                                    parse_day(same->period_start).value_or(*end_day), *end_day, *end_day);
        *same = review;
    } else {
        list->reviews.push_back(review);
    }
    std::ranges::sort(list->reviews, std::ranges::greater{}, &models::Review::period_end);
    if (auto saved = save_document(paths.reviews_file(), *list); !saved) {
        return tl::unexpected(saved.error());
    }
    return review;
}

}  // namespace tc
