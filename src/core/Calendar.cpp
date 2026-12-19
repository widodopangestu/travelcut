#include "core/Calendar.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <set>

namespace tc {

namespace {

using models::ProjectStatus;
using std::chrono::days;
using std::chrono::sys_days;

constexpr int kDaysPerWeek = 7;
constexpr int kSoonDays = 7;  // an empty slot this close gets a reminder

std::string status_word(ProjectStatus s) {
    return nlohmann::json(s).get<std::string>();
}

std::optional<sys_days> date_of(const std::optional<std::string>& text) {
    return text ? parse_day(*text) : std::nullopt;
}

// trip_end, trip_start, else the day the project was created (when the footage was copied).
std::optional<sys_days> footage_day(const models::Project& p) {
    if (auto d = date_of(p.trip_end)) {
        return d;
    }
    if (auto d = date_of(p.trip_start)) {
        return d;
    }
    return parse_day(std::string_view(p.created_at).substr(0, 10));  // NOLINT(readability-magic-numbers)
}

int weekday_of(sys_days d) {
    return static_cast<int>(std::chrono::weekday(d).c_encoding());  // 0 = Sunday
}

bool uploads(ProjectStatus s) {
    return s == ProjectStatus::Scheduled || s == ProjectStatus::Published;
}

}  // namespace

std::optional<sys_days> parse_day(std::string_view text) {
    constexpr std::size_t kLength = 10;
    if (text.size() != kLength || text[4] != '-' || text[7] != '-') {  // NOLINT(readability-magic-numbers)
        return std::nullopt;
    }
    int y = 0;
    unsigned m = 0;
    unsigned d = 0;
    const auto num = [&](std::size_t at, std::size_t len, auto& out) {
        const auto part = text.substr(at, len);
        const auto [end, ec] = std::from_chars(part.data(), std::to_address(part.end()), out);
        return ec == std::errc() && end == std::to_address(part.end());
    };
    if (!num(0, 4, y) || !num(5, 2, m) || !num(8, 2, d)) {  // NOLINT(readability-magic-numbers)
        return std::nullopt;
    }
    const std::chrono::year_month_day ymd{std::chrono::year(y), std::chrono::month(m), std::chrono::day(d)};
    if (!ymd.ok()) {
        return std::nullopt;
    }
    return sys_days(ymd);
}

std::string day_text(sys_days day) {
    const std::chrono::year_month_day ymd(day);
    return std::format("{:04}-{:02}-{:02}", static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()),
                       static_cast<unsigned>(ymd.day()));
}

std::string day_label(sys_days day) {
    static constexpr std::array<std::string_view, kDaysPerWeek> kWeekdays = {"Minggu", "Senin", "Selasa", "Rabu",
                                                                             "Kamis",  "Jumat", "Sabtu"};
    static constexpr std::array<std::string_view, 12> kMonths = {// NOLINT(readability-magic-numbers)
                                                                 "Januari",   "Februari", "Maret",    "April",
                                                                 "Mei",       "Juni",     "Juli",     "Agustus",
                                                                 "September", "Oktober",  "November", "Desember"};
    const std::chrono::year_month_day ymd(day);
    return std::format("{}, {} {} {}", kWeekdays.at(static_cast<std::size_t>(weekday_of(day))),
                       static_cast<unsigned>(ymd.day()), kMonths.at(static_cast<unsigned>(ymd.month()) - 1),
                       static_cast<int>(ymd.year()));
}

std::string day_label(std::string_view date) {
    const auto day = parse_day(date);
    return day ? day_label(*day) : std::string(date);
}

std::vector<sys_days> upload_days(const CalendarConfig& config, sys_days from, sys_days to) {
    std::vector<sys_days> out;
    const int cycle = std::max(kDaysPerWeek, config.cycle_days);
    sys_days anchor{};
    if (auto start = date_of(config.cycle_start)) {
        anchor = *start;
    } else {
        // The first day on upload_weekday after 1970-01-01 (a Thursday).
        anchor = sys_days{} + days((config.upload_weekday - weekday_of(sys_days{}) + kDaysPerWeek) % kDaysPerWeek);
    }
    const auto offset = (from - anchor).count();
    const auto rem = ((offset % cycle) + cycle) % cycle;
    const auto first = from + days(rem == 0 ? 0 : cycle - rem);
    for (auto d = first; d <= to; d += days(cycle)) {
        out.push_back(d);
    }
    return out;
}

VideoBank video_bank(const std::vector<models::Project>& projects, sys_days today, int min_bank) {
    VideoBank bank;
    bank.min = min_bank;
    for (const auto& p : projects) {
        const auto upload = date_of(p.upload_date);
        const bool ready = p.status == ProjectStatus::ReadyToUpload ||
                           (p.status == ProjectStatus::Scheduled && (!upload || *upload >= today));
        if (ready) {
            bank.videos.push_back({p.id, p.name, p.status, p.upload_date});
        }
    }
    // Scheduled first by date, then the ones still waiting for a date.
    std::ranges::sort(bank.videos, [](const BankVideo& a, const BankVideo& b) {
        return std::tuple(!a.upload_date, a.upload_date.value_or(""), a.project) <
               std::tuple(!b.upload_date, b.upload_date.value_or(""), b.project);
    });
    bank.count = static_cast<int>(bank.videos.size());
    return bank;
}

std::vector<UploadSlot> upload_slots(const CalendarConfig& config, const std::vector<models::Project>& projects,
                                     sys_days from, sys_days to, sys_days today) {
    // Slots just outside the range still claim their videos, so a video is never counted twice.
    const auto all = upload_days(config, from - days(config.cycle_days), to + days(config.cycle_days));
    std::vector<std::pair<sys_days, const models::Project*>> uploads_by_day;
    for (const auto& p : projects) {
        if (auto d = date_of(p.upload_date); d && uploads(p.status)) {
            uploads_by_day.emplace_back(*d, &p);
        }
    }
    std::ranges::sort(uploads_by_day, {}, [](const auto& e) { return std::tuple(e.first, e.second->id); });
    std::set<std::string> used;
    std::vector<UploadSlot> out;
    for (const auto slot : all) {
        const models::Project* best = nullptr;
        auto best_gap = days(kSlotWindowDays + 1);
        for (const auto& [day, project] : uploads_by_day) {
            const auto gap = day > slot ? day - slot : slot - day;
            if (gap <= days(kSlotWindowDays) && gap < best_gap && !used.contains(project->id)) {
                best = project;
                best_gap = gap;
            }
        }
        if (best != nullptr) {
            used.insert(best->id);
        }
        if (slot < from || slot > to) {
            continue;
        }
        UploadSlot s;
        s.date = day_text(slot);
        if (slot < today) {
            s.state = best != nullptr ? "terpenuhi" : "terlewat";
        } else {
            s.state = best != nullptr ? "terisi" : "kosong";
        }
        if (best != nullptr) {
            s.project = best->id;
        }
        out.push_back(std::move(s));
    }
    return out;
}

Result<CalendarView> build_calendar(const CalendarInput& input) {
    const auto today = parse_day(input.today);
    if (!today) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal hari ini \"" + input.today + "\" tidak valid.");
    }
    const std::string month = input.month.empty() ? input.today.substr(0, 7) : input.month;  // NOLINT
    const auto first = parse_day(month + "-01");
    if (month.size() != 7 || !first) {  // NOLINT(readability-magic-numbers)
        return make_error(ErrorCode::InvalidArgument,
                          "Bulan \"" + month + "\" harus berformat TTTT-BB, misalnya 2026-12.");
    }
    const std::chrono::year_month_day ymd(*first);
    const sys_days last{(ymd.year() / ymd.month() / std::chrono::last)};
    const auto& cfg = input.config;

    CalendarView view;
    view.month = month;
    view.today = input.today;

    // ---- events of the month
    for (const auto& p : input.projects) {
        const auto start = date_of(p.trip_start);
        const auto end = date_of(p.trip_end).value_or(start.value_or(sys_days{}));
        if (start && *start <= last && end >= *first) {
            view.events.push_back({"trip", day_text(*start), p.trip_end ? std::optional(day_text(end)) : std::nullopt,
                                   p.id, p.name,
                                   p.trip_type == models::TripType::Casual ? "trip santai" : "syuting penuh"});
        }
        if (const auto up = date_of(p.upload_date); up && *up >= *first && *up <= last) {
            const bool live = p.status == ProjectStatus::Published;
            view.events.push_back({live ? "tayang" : "jadwal", day_text(*up), std::nullopt, p.id, p.name,
                                   live ? "sudah tayang" : "rencana tayang (" + status_word(p.status) + ")"});
        }
    }
    std::ranges::sort(view.events, {}, [](const CalendarEvent& e) { return std::tuple(e.date, e.kind, e.project); });

    view.slots = upload_slots(cfg, input.projects, *first, last, *today);
    view.bank = video_bank(input.projects, *today, cfg.min_bank);

    // ---- rhythm
    auto& r = view.rhythm;
    r.cycle_days = cfg.cycle_days;
    r.upload_weekday = cfg.upload_weekday;
    r.long_videos_per_cycle = cfg.long_videos_per_cycle;
    r.shorts_per_cycle = cfg.shorts_per_cycle;
    r.yearly_target = cfg.yearly_target;
    const std::chrono::year_month_day now(*today);
    const sys_days year_start{now.year() / 1 / 1};
    const sys_days year_end{now.year() / 12 / 31};  // NOLINT(readability-magic-numbers)
    int published_total = 0;
    for (const auto& p : input.projects) {
        if (p.status != ProjectStatus::Published) {
            continue;
        }
        ++published_total;
        if (const auto up = date_of(p.upload_date); up && *up >= year_start && *up <= year_end) {
            ++r.published_this_year;
        }
    }
    const double year_part = static_cast<double>((*today - year_start).count() + 1) /
                             static_cast<double>((year_end - year_start).count() + 1);
    r.expected_by_now = static_cast<int>(cfg.yearly_target * year_part);
    const auto ahead = upload_slots(cfg, input.projects, *today, *today + days(cfg.cycle_days), *today);
    if (!ahead.empty()) {
        r.next_slot = ahead.front();
    }

    // ---- gentle notes
    auto& notes = view.notes;
    if (view.bank.count < cfg.min_bank) {
        std::string msg;
        if (published_total == 0) {
            msg = std::format(
                "Sebelum video pertama tayang, enaknya kumpulkan dulu 3–4 video jadi. Sekarang ada {}. "
                "Tidak perlu buru-buru.",
                view.bank.count);
        } else if (view.bank.count == 0) {
            msg =
                "Bank video sedang kosong. Kalau ada waktu luang, cicil satu video dari footage yang sudah ada; "
                "30 menit per malam sudah cukup.";
        } else {
            msg = std::format(
                "Bank video tinggal {} (patokan santai: {}). Kalau sempat, cicil satu video lagi; "
                "tidak harus minggu ini.",
                view.bank.count, cfg.min_bank);
        }
        notes.push_back({"bank", "bank", msg, std::nullopt});
    }
    for (const auto& p : input.projects) {
        const auto up = date_of(p.upload_date);
        if (p.status == ProjectStatus::Scheduled && up && *up < *today) {
            notes.push_back({"jadwal_lewat:" + p.id, "jadwal_lewat",
                             std::format("Jadwal tayang {} ({}) sudah lewat. Kalau videonya sudah tayang, ubah "
                                         "statusnya menjadi Tayang agar kalender tetap rapi.",
                                         p.name, day_label(*up)),
                             p.id});
        }
        if (p.status != ProjectStatus::Planned && p.status != ProjectStatus::Recorded) {
            continue;
        }
        const auto since = footage_day(p);
        if (!since || *since > *today) {
            continue;
        }
        const auto waited = (*today - *since).count();
        if (waited >= cfg.stale_footage_days) {
            notes.push_back({"footage:" + p.id, "footage",
                             std::format("Footage {} sudah {} minggu menunggu. Mau dicicil 30 menit malam ini? Kalau "
                                         "memang tidak akan dipakai, arsipkan saja; itu juga tidak apa-apa.",
                                         p.name, waited / kDaysPerWeek),
                             p.id});
        }
    }
    if (r.next_slot && r.next_slot->state == "kosong") {
        const auto day = *parse_day(r.next_slot->date);
        if (day - *today <= days(kSoonDays)) {
            const auto waiting = std::ranges::find_if(
                view.bank.videos, [](const BankVideo& v) { return v.status == ProjectStatus::ReadyToUpload; });
            std::string msg;
            if (waiting != view.bank.videos.end()) {
                msg = std::format("Slot tayang {} masih kosong. {} sudah siap; jadwalkan kalau keluarga setuju.",
                                  day_label(day), waiting->name);
            } else {
                msg = std::format(
                    "Slot tayang {} masih kosong dan belum ada video siap. Melewatkan satu slot tidak "
                    "apa-apa; liburan tetap nomor satu.",
                    day_label(day));
            }
            notes.push_back({"slot:" + r.next_slot->date, "slot", msg,
                             waiting != view.bank.videos.end() ? std::optional(waiting->project) : std::nullopt});
        }
    }
    // Two full shoots in a row: suggest an easy trip next (the rhythm alternates them).
    std::vector<const models::Project*> trips;
    for (const auto& p : input.projects) {
        if (auto start = date_of(p.trip_start); start && *start <= *today + days(cfg.cycle_days)) {
            trips.push_back(&p);
        }
    }
    std::ranges::sort(trips, {}, [](const models::Project* p) { return *p->trip_start; });
    if (trips.size() >= 2) {
        const auto* a = trips[trips.size() - 2];
        const auto* b = trips.back();
        const auto gap = *parse_day(*b->trip_start) - *parse_day(*a->trip_start);
        if (a->trip_type == models::TripType::FullShoot && b->trip_type == models::TripType::FullShoot &&
            gap <= days(cfg.cycle_days)) {
            notes.push_back({"ritme:" + b->id, "ritme",
                             "Dua trip terakhir sama-sama syuting penuh. Trip berikutnya boleh santai: Shorts saja, "
                             "atau tanpa kamera sama sekali.",
                             b->id});
        }
    }
    std::optional<sys_days> review_from = date_of(input.last_review);
    if (!review_from) {
        for (const auto& p : input.projects) {
            if (const auto made = parse_day(std::string_view(p.created_at).substr(0, 10));  // NOLINT
                made && (!review_from || *made < *review_from)) {
                review_from = made;
            }
        }
    }
    if (review_from && *today - *review_from >= days(cfg.review_every_days)) {
        notes.push_back(
            {"evaluasi", "evaluasi",
             input.last_review
                 ? "Sudah sekitar 3 bulan sejak evaluasi terakhir. Luangkan 15 menit bersama keluarga: masih "
                   "menyenangkan? Apa yang mau diubah?"
                 : "Sudah sekitar 3 bulan sejak proyek pertama. Waktunya evaluasi keluarga yang pertama: "
                   "masih menyenangkan? Apa yang mau diubah?",
             std::nullopt});
    }
    return view;
}

}  // namespace tc
