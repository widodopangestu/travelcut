#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Models.hpp"

namespace tc {

// "2026-12-26" -> a day; nullopt for anything that is not a real date.
std::optional<std::chrono::sys_days> parse_day(std::string_view text);
std::string day_text(std::chrono::sys_days day);
// "Sabtu, 26 Desember 2026"
std::string day_label(std::chrono::sys_days day);
// The same for a "YYYY-MM-DD" text; text that is not a date is returned unchanged.
std::string day_label(std::string_view date);

// Long-video upload days of the rhythm from `from` to `to` (inclusive), oldest first.
// cycle_start (if set) is one of the days; otherwise days fall on upload_weekday in a fixed
// cycle counted from 1970, so they do not move when the program restarts.
std::vector<std::chrono::sys_days> upload_days(const CalendarConfig& config, std::chrono::sys_days from,
                                               std::chrono::sys_days to);

// A project uploaded this many days before or after a slot fills it.
inline constexpr int kSlotWindowDays = 3;

struct CalendarEvent {
    std::string kind;  // trip | jadwal | tayang
    std::string date;
    std::optional<std::string> end;  // last day of a trip
    std::string project;
    std::string name;
    std::string detail;
};
TC_DEFINE_JSON(CalendarEvent, kind, date, end, project, name, detail)

struct UploadSlot {
    std::string date;
    std::string state;  // terisi | kosong (today or later), terpenuhi | terlewat (past)
    std::optional<std::string> project;
};
TC_DEFINE_JSON(UploadSlot, date, state, project)

// A friendly reminder; never an error. id is stable so the web app shows each one once a day.
struct GentleNote {
    std::string id;
    std::string kind;  // bank | footage | jadwal_lewat | slot | ritme | evaluasi
    std::string message;
    std::optional<std::string> project;
};
TC_DEFINE_JSON(GentleNote, id, kind, message, project)

struct BankVideo {
    std::string project;
    std::string name;
    models::ProjectStatus status{models::ProjectStatus::ReadyToUpload};
    std::optional<std::string> upload_date;
};
TC_DEFINE_JSON(BankVideo, project, name, status, upload_date)

// Finished videos that have not gone live yet: siap_upload, and terjadwal for today or later.
struct VideoBank {
    int count{0};
    int min{0};
    std::vector<BankVideo> videos;
};
TC_DEFINE_JSON(VideoBank, count, min, videos)

struct Rhythm {
    int cycle_days{0};
    int upload_weekday{0};
    int long_videos_per_cycle{0};
    int shorts_per_cycle{0};
    int yearly_target{0};
    int published_this_year{0};
    int expected_by_now{0};  // yearly_target spread evenly over the year
    std::optional<UploadSlot> next_slot;
};
TC_DEFINE_JSON(Rhythm, cycle_days, upload_weekday, long_videos_per_cycle, shorts_per_cycle, yearly_target,
               published_this_year, expected_by_now, next_slot)

struct CalendarView {
    std::string month;  // YYYY-MM
    std::string today;
    std::vector<CalendarEvent> events;
    std::vector<UploadSlot> slots;  // upload days of the month
    VideoBank bank;
    Rhythm rhythm;
    std::vector<GentleNote> notes;
};
TC_DEFINE_JSON(CalendarView, month, today, events, slots, bank, rhythm, notes)

struct CalendarInput {
    std::vector<models::Project> projects;
    std::string today;  // YYYY-MM-DD
    std::string month;  // YYYY-MM; empty: the month of today
    CalendarConfig config;
    std::optional<std::string> last_review;  // date of the latest family review
};

Result<CalendarView> build_calendar(const CalendarInput& input);

// The bank alone (Dashboard), same rules as build_calendar.
VideoBank video_bank(const std::vector<models::Project>& projects, std::chrono::sys_days today, int min_bank);

// Slots from `from` to `to` with their state, each project filling at most one slot.
std::vector<UploadSlot> upload_slots(const CalendarConfig& config, const std::vector<models::Project>& projects,
                                     std::chrono::sys_days from, std::chrono::sys_days to, std::chrono::sys_days today);

}  // namespace tc
