#include <thread>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/ContentCalendar.hpp"
#include "app/Projects.hpp"
#include "core/Calendar.hpp"
#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "core/WorkTime.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using models::ProjectStatus;
using std::chrono::days;

namespace {

std::chrono::sys_days day(const char* text) {
    return *parse_day(text);
}

models::Project project(const std::string& id, ProjectStatus status, std::optional<std::string> upload = {},
                        std::optional<std::string> trip_start = {}, std::optional<std::string> trip_end = {},
                        models::TripType type = models::TripType::FullShoot) {
    models::Project p;
    p.id = id;
    p.name = "Trip " + id;
    p.status = status;
    p.upload_date = std::move(upload);
    p.trip_start = std::move(trip_start);
    p.trip_end = std::move(trip_end);
    p.trip_type = type;
    p.created_at = "2026-12-01T08:00:00Z";
    p.input_dirs = {"/footage"};
    return p;
}

// Fortnightly on Saturdays, aligned on 2026-12-05 (a Saturday).
CalendarConfig rhythm() {
    CalendarConfig c;
    c.cycle_start = "2026-12-05";
    return c;
}

const GentleNote* note(const CalendarView& v, std::string_view kind) {
    const auto it = std::ranges::find(v.notes, kind, &GentleNote::kind);
    return it == v.notes.end() ? nullptr : &*it;
}

CalendarView calendar(std::vector<models::Project> projects, const char* today = "2026-12-14",
                      std::optional<std::string> last_review = "2026-12-01") {
    CalendarInput in;
    in.projects = std::move(projects);
    in.today = today;
    in.config = rhythm();
    in.last_review = std::move(last_review);
    auto view = build_calendar(in);
    REQUIRE(view);
    return *view;
}

}  // namespace

TEST_CASE("dates are parsed strictly and written in Indonesian", "[calendar]") {
    CHECK(day_text(day("2026-12-26")) == "2026-12-26");
    CHECK(day_label(day("2026-12-26")) == "Sabtu, 26 Desember 2026");
    CHECK(day_label(day("2027-01-04")) == "Senin, 4 Januari 2027");
    CHECK_FALSE(parse_day("2026-02-30"));
    CHECK_FALSE(parse_day("26-12-2026"));
    CHECK_FALSE(parse_day("2026-1-05"));
    CHECK_FALSE(parse_day("2026-12-0x"));
    CHECK_FALSE(parse_day(""));
}

TEST_CASE("upload days follow the weekday and the cycle", "[calendar]") {
    CalendarConfig c;  // every 14 days on Saturday
    const auto list = upload_days(c, day("2026-12-01"), day("2027-01-31"));
    REQUIRE(list.size() >= 4);
    for (std::size_t i = 0; i < list.size(); ++i) {
        CHECK(std::chrono::weekday(list[i]) == std::chrono::Saturday);
        if (i > 0) {
            CHECK((list[i] - list[i - 1]) == days(14));
        }
    }
    // The same days whatever range is asked: the cycle does not move.
    const auto later = upload_days(c, list[1], list[1] + days(30));
    CHECK(later.front() == list[1]);

    const auto aligned = upload_days(rhythm(), day("2026-12-01"), day("2026-12-31"));
    CHECK(aligned == std::vector{day("2026-12-05"), day("2026-12-19")});

    CalendarConfig weekly;
    weekly.cycle_days = 7;
    weekly.upload_weekday = 3;  // Wednesday
    const auto w = upload_days(weekly, day("2026-12-01"), day("2026-12-31"));
    CHECK(w.size() == 5);
    CHECK(day_text(w.front()) == "2026-12-02");
}

TEST_CASE("the video bank counts finished videos that are not live yet", "[calendar]") {
    const auto today = day("2026-12-14");
    const std::vector projects = {
        project("siap", ProjectStatus::ReadyToUpload), project("nanti", ProjectStatus::Scheduled, "2026-12-19"),
        project("lewat", ProjectStatus::Scheduled, "2026-12-01"),
        project("tayang", ProjectStatus::Published, "2026-12-05"), project("edit", ProjectStatus::Edited)};
    const auto bank = video_bank(projects, today, 2);
    CHECK(bank.count == 2);
    CHECK(bank.min == 2);
    REQUIRE(bank.videos.size() == 2);
    CHECK(bank.videos[0].project == "nanti");  // dated first
    CHECK(bank.videos[1].project == "siap");
}

TEST_CASE("upload slots know whether a video went live around that day", "[calendar]") {
    const std::vector projects = {project("a", ProjectStatus::Published, "2026-12-06"),
                                  project("b", ProjectStatus::Scheduled, "2027-01-02")};
    const auto slots = upload_slots(rhythm(), projects, day("2026-12-01"), day("2027-01-31"), day("2026-12-14"));
    REQUIRE(slots.size() == 5);
    CHECK(slots[0].date == "2026-12-05");
    CHECK(slots[0].state == "terpenuhi");
    CHECK(slots[0].project == "a");
    CHECK(slots[1].state == "kosong");  // 2026-12-19
    CHECK(slots[2].state == "terisi");  // 2027-01-02
    CHECK(slots[2].project == "b");
    CHECK(slots[3].state == "kosong");

    // One video fills one slot; a slot without a video in the past is missed.
    const auto past = upload_slots(rhythm(), projects, day("2026-11-01"), day("2026-12-31"), day("2027-01-10"));
    CHECK(std::ranges::count(past, std::string("terpenuhi"), &UploadSlot::state) == 1);
    CHECK(std::ranges::count(past, std::string("terlewat"), &UploadSlot::state) == static_cast<long>(past.size()) - 1);
}

TEST_CASE("the calendar lists the trips and uploads of the month", "[calendar]") {
    auto view = calendar(
        {project("a", ProjectStatus::Published, "2026-12-05", "2026-11-28", "2026-12-01"),
         project("b", ProjectStatus::Scheduled, "2026-12-19", "2026-12-12", "2026-12-13", models::TripType::Casual),
         project("c", ProjectStatus::Planned, {}, "2027-01-09")});
    CHECK(view.month == "2026-12");
    REQUIRE(view.events.size() == 4);
    CHECK(view.events[0].kind == "trip");  // started in November, ends in December
    CHECK(view.events[0].end == "2026-12-01");
    CHECK(view.events[1].kind == "tayang");
    CHECK(view.events[2].kind == "trip");
    CHECK(view.events[2].detail == "trip santai");
    CHECK(view.events[3].kind == "jadwal");
    CHECK(view.slots.size() == 2);
    CHECK(view.rhythm.published_this_year == 1);
    CHECK(view.rhythm.yearly_target == 26);
    CHECK(view.rhythm.expected_by_now == 24);  // 348 of 365 days
    REQUIRE(view.rhythm.next_slot);
    CHECK(view.rhythm.next_slot->date == "2026-12-19");
    CHECK(view.rhythm.next_slot->state == "terisi");

    CalendarInput in;
    in.today = "2026-12-14";
    in.month = "2027-01";
    in.projects = {project("c", ProjectStatus::Planned, {}, "2027-01-09")};
    auto january = build_calendar(in);
    REQUIRE(january);
    CHECK(january->events.size() == 1);

    in.month = "2027-13";
    CHECK(build_calendar(in).error().code == ErrorCode::InvalidArgument);
    in.month = "";
    in.today = "kemarin";
    CHECK(build_calendar(in).error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("rhythm reminders are gentle and only appear when useful", "[calendar]") {
    SECTION("nothing to say when the bank is full and nothing waits") {
        auto view = calendar({project("a", ProjectStatus::Published, "2026-12-05"),
                              project("b", ProjectStatus::Scheduled, "2026-12-19"),
                              project("c", ProjectStatus::ReadyToUpload)});
        CHECK(view.bank.count == 2);
        CHECK(view.notes.empty());
    }
    SECTION("before the first upload: build a bank of 3-4 videos first") {
        auto view = calendar({project("a", ProjectStatus::Edited)});
        const auto* n = note(view, "bank");
        REQUIRE(n != nullptr);
        CHECK_THAT(n->message, ContainsSubstring("3–4 video"));
        CHECK_THAT(n->message, ContainsSubstring("Tidak perlu buru-buru"));
    }
    SECTION("an empty bank after the first upload") {
        auto view = calendar({project("a", ProjectStatus::Published, "2026-12-05")});
        REQUIRE(note(view, "bank") != nullptr);
        CHECK_THAT(note(view, "bank")->message, ContainsSubstring("Bank video sedang kosong"));
    }
    SECTION("a bank below the minimum") {
        auto view = calendar(
            {project("a", ProjectStatus::Published, "2026-12-05"), project("b", ProjectStatus::ReadyToUpload)});
        CHECK_THAT(note(view, "bank")->message, ContainsSubstring("tinggal 1"));
    }
    SECTION("footage that waited three weeks, counted from the end of the trip") {
        auto view = calendar({project("lama", ProjectStatus::Recorded, {}, "2026-11-15", "2026-11-22"),
                              project("baru", ProjectStatus::Recorded, {}, "2026-12-06", "2026-12-07"),
                              project("nanti", ProjectStatus::Planned, {}, "2027-01-09")});
        const auto stale = std::ranges::count(view.notes, std::string("footage"), &GentleNote::kind);
        CHECK(stale == 1);
        const auto* n = note(view, "footage");
        CHECK(n->project == "lama");
        CHECK(n->id == "footage:lama");
        CHECK_THAT(n->message, ContainsSubstring("3 minggu"));
        CHECK_THAT(n->message, ContainsSubstring("tidak apa-apa"));
    }
    SECTION("a schedule that passed without changing the status") {
        auto view = calendar({project("a", ProjectStatus::Scheduled, "2026-12-12")});
        const auto* n = note(view, "jadwal_lewat");
        REQUIRE(n != nullptr);
        CHECK_THAT(n->message, ContainsSubstring("Sabtu, 12 Desember 2026"));
    }
    SECTION("an empty slot next week") {
        auto ready = calendar({project("a", ProjectStatus::ReadyToUpload)});
        const auto* n = note(ready, "slot");
        REQUIRE(n != nullptr);
        CHECK(n->id == "slot:2026-12-19");
        CHECK(n->project == "a");
        CHECK_THAT(n->message, ContainsSubstring("Trip a sudah siap"));

        auto none = calendar({project("a", ProjectStatus::Edited)});
        CHECK_THAT(note(none, "slot")->message, ContainsSubstring("liburan tetap nomor satu"));

        auto far = calendar({project("a", ProjectStatus::Edited)}, "2026-12-06");  // next slot in 13 days
        CHECK(note(far, "slot") == nullptr);
    }
    SECTION("two full shoots in a row suggest an easy trip") {
        auto view = calendar({project("a", ProjectStatus::Recorded, {}, "2026-12-05"),
                              project("b", ProjectStatus::Planned, {}, "2026-12-19")});
        REQUIRE(note(view, "ritme") != nullptr);
        CHECK_THAT(note(view, "ritme")->message, ContainsSubstring("boleh santai"));

        auto alternating =
            calendar({project("a", ProjectStatus::Recorded, {}, "2026-12-05"),
                      project("b", ProjectStatus::Planned, {}, "2026-12-19", {}, models::TripType::Casual)});
        CHECK(note(alternating, "ritme") == nullptr);
    }
    SECTION("the family review every 3 months") {
        CHECK(note(calendar({}, "2026-12-14", "2026-09-10"), "evaluasi") != nullptr);
        CHECK(note(calendar({}, "2026-12-14", "2026-10-10"), "evaluasi") == nullptr);
        auto first = calendar({project("a", ProjectStatus::Published, "2026-12-05")}, "2027-03-02", std::nullopt);
        REQUIRE(note(first, "evaluasi") != nullptr);
        CHECK_THAT(note(first, "evaluasi")->message, ContainsSubstring("yang pertama"));
    }
}

TEST_CASE("work time is recorded per step, also from several writers at once", "[calendar][worklog]") {
    test::StageFixture f;
    CHECK(load_work_log(f.paths, f.project)->manual.empty());

    auto added = add_manual_work(f.paths, f.project, {"rencana_edit", 30, "2026-12-14", "malam", {}});
    REQUIRE(added);
    CHECK(added->manual.back().source == models::WorkSource::Manual);
    CHECK(add_manual_work(f.paths, f.project, {"ngopi", 30, "2026-12-14", "", {}}).error().code ==
          ErrorCode::InvalidArgument);
    CHECK_THAT(add_manual_work(f.paths, f.project, {"preview", 0, "2026-12-14", "", {}}).error().message,
               ContainsSubstring("1440"));
    CHECK(add_manual_work(f.paths, f.project, {"preview", 2000, "2026-12-14", "", {}}).has_value() == false);
    CHECK(add_manual_work(f.paths, f.project, {"preview", 10, "14-12-2026", "", {}}).has_value() == false);

    // Active time from the web app goes into one automatic entry per step and day.
    REQUIRE(add_active_time(f.paths, f.project, "klip_scene", 60, "2026-12-14"));
    REQUIRE(add_active_time(f.paths, f.project, "klip_scene", 90, "2026-12-14"));
    REQUIRE(add_active_time(f.paths, f.project, "klip_scene", 1, "2026-12-15"));
    CHECK(add_active_time(f.paths, f.project, "klip_scene", 301, "2026-12-15").error().code ==
          ErrorCode::InvalidArgument);
    CHECK_FALSE(add_active_time(f.paths, f.project, "klip_scene", 0, "2026-12-15"));
    CHECK_FALSE(add_active_time(f.paths, f.project, "x", 10, "2026-12-15"));
    CHECK_FALSE(add_active_time(f.paths, f.project, "klip_scene", 10, "besok"));
    auto log = load_work_log(f.paths, f.project);
    REQUIRE(log);
    REQUIRE(log->manual.size() == 3);
    CHECK(log->manual[1].source == models::WorkSource::Auto);
    CHECK(log->manual[1].minutes == 2.5);
    CHECK(log->manual[2].minutes == 0.1);  // never 0, the schema needs more than 0

    // Stage runs and heartbeats written at the same time: nothing is lost.
    std::vector<std::jthread> writers;
    for (int t = 0; t < 4; ++t) {
        writers.emplace_back([&f, t] {
            for (int i = 0; i < 10; ++i) {
                if (t % 2 == 0) {
                    (void)add_active_time(f.paths, f.project, "preview", 6, "2026-12-16");
                } else {
                    (void)add_stage_run(f.paths, f.project, {"render", "2026-12-16T10:00:00Z", 60, {}});
                }
            }
        });
    }
    writers.clear();
    log = load_work_log(f.paths, f.project);
    CHECK(log->stage_runs.size() == 20);
    const auto preview = std::ranges::find(log->manual, std::string("preview"), &models::ManualWork::step);
    REQUIRE(preview != log->manual.end());
    CHECK(preview->minutes == 2.0);  // 20 reports of 6 s

    auto p = load_project(f.paths, f.project);
    const auto summary = summarize_work(*p, *log);
    CHECK(summary.manual_min == 34.6);
    CHECK(summary.auto_min == 4.6);
    CHECK(summary.machine_min == 20.0);
    CHECK(summary.steps.at("klip_scene") == 2.6);
}

TEST_CASE("the average hours per video counts published videos with recorded time", "[calendar][worklog]") {
    WorkSummary a{
        "a", "A", ProjectStatus::Published, "2026-12-05", 240, 0, 50, {{"rencana_edit", 120}, {"final", 120}}};
    WorkSummary b{"b", "B", ProjectStatus::Published, "2026-12-19", 120, 60, 40, {{"rencana_edit", 120}}};
    WorkSummary c{"c", "C", ProjectStatus::Edited, {}, 600, 0, 0, {{"rencana_edit", 600}}};
    WorkSummary d{"d", "D", ProjectStatus::Published, "2026-11-01", 0, 0, 30, {}};
    const auto o = work_overview({a, b, c, d}, 4.0);
    CHECK(o.counted == 2);
    CHECK(o.avg_hours == 3.0);
    CHECK(o.avg_step_min.at("rencana_edit") == 120.0);
    CHECK(o.avg_step_min.at("final") == 60.0);
    CHECK(o.videos.size() == 4);
    CHECK(o.target_hours == 4.0);
    CHECK_FALSE(work_overview({c}, 4.0).avg_hours);
    CHECK(work_steps().size() == 11);
    CHECK(check_work_step("sesudah_tayang"));
    CHECK_THAT(check_work_step("tidur").error().message, ContainsSubstring("rencana_rekam"));
}

TEST_CASE("project status and plan changes for the calendar", "[calendar][status]") {
    test::StageFixture f;
    // terjadwal needs a quality report first, and a date.
    auto no_date = change_project_status(f.paths, f.project, ProjectStatus::Scheduled);
    REQUIRE_FALSE(no_date);
    CHECK_THAT(no_date.error().message, ContainsSubstring("--tanggal"));
    CHECK(change_project_status(f.paths, f.project, ProjectStatus::Scheduled, "2027-02-30").error().code ==
          ErrorCode::InvalidArgument);
    auto scheduled = change_project_status(f.paths, f.project, ProjectStatus::Scheduled, "2027-01-02");
    REQUIRE_FALSE(scheduled);  // date ok, but no quality report yet
    CHECK_THAT(scheduled.error().message, ContainsSubstring("pemeriksa kualitas"));
    CHECK_FALSE(load_project(f.paths, f.project)->upload_date);  // nothing saved on failure

    auto published = change_project_status(f.paths, f.project, ProjectStatus::Published, "2026-12-05");
    REQUIRE(published);
    CHECK(published->upload_date == "2026-12-05");

    using nlohmann::json;
    auto plan = change_project_plan(
        f.paths, f.project,
        {{"trip_start", "2026-11-28"}, {"trip_end", "2026-11-29"}, {"trip_type", "santai"}, {"name", "Pantai Contoh"}});
    REQUIRE(plan);
    CHECK(plan->trip_type == models::TripType::Casual);
    CHECK(load_project(f.paths, f.project)->name == "Pantai Contoh");
    CHECK(change_project_plan(f.paths, f.project, {{"upload_date", nullptr}})->upload_date == std::nullopt);
    CHECK_THAT(change_project_plan(f.paths, f.project, {{"trip_end", "2026-11-01"}}).error().message,
               ContainsSubstring("sebelum tanggal mulai"));
    CHECK_THAT(change_project_plan(f.paths, f.project, {{"trip_start", "28-11-2026"}}).error().message,
               ContainsSubstring("Tanggal mulai trip"));
    CHECK_THAT(change_project_plan(f.paths, f.project, {{"status", "tayang"}}).error().message,
               ContainsSubstring("tidak bisa diubah di sini"));
    CHECK_FALSE(change_project_plan(f.paths, f.project, {{"trip_type", "liburan"}}));
    CHECK_FALSE(change_project_plan(f.paths, f.project, {{"name", ""}}));
    CHECK_FALSE(change_project_plan(f.paths, f.project, json::array()));
    CHECK(change_project_plan(f.paths, "tidak-ada", json::object()).error().code == ErrorCode::NotFound);

    // A scheduled video keeps its date.
    auto p = *load_project(f.paths, f.project);
    p.status = ProjectStatus::Scheduled;
    p.upload_date = "2027-01-02";
    REQUIRE(save_project(f.paths, p));
    CHECK(change_project_plan(f.paths, f.project, {{"upload_date", nullptr}}).error().code == ErrorCode::Validation);
}

TEST_CASE("the 3-monthly review stores the family's answers with the numbers", "[calendar][review]") {
    test::StageFixture f;
    CalendarConfig cfg = rhythm();
    auto p = *load_project(f.paths, f.project);
    p.created_at = "2026-09-01T08:00:00Z";
    p.status = ProjectStatus::Published;
    p.upload_date = "2026-11-21";
    p.trip_start = "2026-11-14";
    REQUIRE(save_project(f.paths, p));
    REQUIRE(add_manual_work(f.paths, f.project, {"rencana_edit", 180, "2026-11-16", "", {}}));
    REQUIRE(add_manual_work(f.paths, f.project, {"publikasi", 60, "2026-08-01", "", {}}));  // before the period

    auto period = current_review_period(f.paths, cfg, "2026-12-14");
    REQUIRE(period);
    CHECK(period->start == "2026-09-01");
    CHECK(period->due);
    CHECK(period->stats.published == 1);
    CHECK(period->stats.manual_hours == 3.0);
    CHECK(period->stats.avg_hours_per_video == 4.0);  // all time of the published video
    CHECK(period->stats.trips_full == 1);
    CHECK(period->stats.slots_met == 1);  // 2026-11-21 is an upload day
    CHECK(period->stats.slots_total == 7);

    CHECK(load_reviews(f.paths)->reviews.empty());
    auto saved =
        save_review(f.paths, cfg, {models::FunAnswer::Somewhat, "trip santai", "kurangi drone", ""}, "2026-12-14");
    REQUIRE(saved);
    CHECK(saved->id == "evaluasi-2026-12-14");
    CHECK(saved->period_start == "2026-09-01");
    CHECK(saved->stats.published == 1);
    // Saving again the same day replaces the answer and keeps the period.
    auto again = save_review(f.paths, cfg, {models::FunAnswer::Yes, "trip santai", "", "sudah dibahas"}, "2026-12-14");
    REQUIRE(again);
    CHECK(again->period_start == "2026-09-01");
    auto list = load_reviews(f.paths);
    REQUIRE(list->reviews.size() == 1);
    CHECK(list->reviews[0].still_fun == models::FunAnswer::Yes);

    auto next = current_review_period(f.paths, cfg, "2027-01-10");
    CHECK(next->start == "2026-12-15");
    CHECK_FALSE(next->due);
    CHECK(current_review_period(f.paths, cfg, "2027-03-14")->due);
    CHECK(current_review_period(f.paths, cfg, "bukan").error().code == ErrorCode::InvalidArgument);
    CHECK_FALSE(save_review(f.paths, cfg, {models::FunAnswer::Yes, std::string(2001, 'x'), "", ""}, "2027-01-10"));

    // The calendar knows about the last review.
    auto view = load_calendar(f.paths, cfg, "2026-12-20", "");
    REQUIRE(view);
    CHECK(note(*view, "evaluasi") == nullptr);
}

TEST_CASE("the rhythm settings come from config.yaml with defaults", "[calendar][config]") {
    test::StageFixture f;
    auto config = load_config(f.paths.config_file());
    REQUIRE(config);
    CHECK(config->calendar.cycle_days == 14);
    CHECK(config->calendar.upload_weekday == 6);
    CHECK(config->calendar.yearly_target == 26);
    CHECK(config->calendar.min_bank == 2);
    CHECK_FALSE(config->calendar.cycle_start);
    test::write_file(f.paths.config_file(), "schema_version: 1\ncalendar:\n  cycle_days: 10\n");
    CHECK_FALSE(load_config(f.paths.config_file()));  // only whole weeks
}

TEST_CASE("a worklog from before Fase 10 still loads", "[calendar][migration]") {
    test::StageFixture f;
    test::write_file(
        f.paths.project_file(f.project, "worklog.json"),
        R"({"schema_version":1,"stage_runs":[],"manual":[{"step":"preview","minutes":20,"date":"2026-07-01","note":""}]})");
    auto log = load_work_log(f.paths, f.project);
    REQUIRE(log);
    CHECK_FALSE(log->manual[0].source);
    REQUIRE(add_active_time(f.paths, f.project, "preview", 60, "2026-07-01"));
    CHECK(load_work_log(f.paths, f.project)->manual.size() == 2);  // a manual entry is never merged
}
