#include "core/ShotEvaluation.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::int64_t kSecondsPerDay = 86400;
constexpr double kSecondsPerHour = 3600.0;
constexpr double kDefaultUtcOffsetH = 7.0;  // WIB
constexpr double kTalkingShare = 0.5;
constexpr int kQuarterTurn = 90;
constexpr int kThreeQuarterTurn = 270;
constexpr double kPercent = 100.0;
constexpr std::size_t kMaxSuggestions = 6;
constexpr std::size_t kImbalanceSuggestions = 2;
constexpr int kSecondsPerMinute = 60;

std::string json_name(const auto& value) {
    return nlohmann::json(value).template get<std::string>();
}

int priority_rank(models::ShotPriority p) {
    switch (p) {
    case models::ShotPriority::Required:
        return 0;
    case models::ShotPriority::Good:
        return 1;
    case models::ShotPriority::Optional:
        return 2;
    }
    return 2;
}

bool compatible(models::ShotCategory wanted, models::ShotCategory found) {
    return wanted == found || (wanted == models::ShotCategory::Establishing && found == models::ShotCategory::Drone);
}

bool orientation_ok(models::Orientation wanted, models::Orientation found) {
    return wanted == models::Orientation::Any || wanted == found;
}

std::string orientation_label(models::Orientation o) {
    switch (o) {
    case models::Orientation::Landscape:
        return "horizontal";
    case models::Orientation::Portrait:
        return "vertikal";
    case models::Orientation::Any:
        return "bebas";
    }
    return "bebas";
}

std::string clock(double seconds) {
    const int s = static_cast<int>(std::lround(std::max(seconds, 0.0)));
    return std::format("{}:{:02}", s / kSecondsPerMinute, s % kSecondsPerMinute);
}

std::string where(const ClassifiedShot& s) {
    return std::format("{} {}–{}", s.clip_name, clock(s.start_s), clock(s.end_s));
}

// Why a candidate cannot fulfil the item (empty = it can).
std::string shortcoming(const models::ShotItem& item, const ClassifiedShot& s) {
    std::vector<std::string> reasons;
    if (const auto problems = s.major_problems(); !problems.empty()) {
        reasons.push_back(problems);
    }
    if (s.duration_s() + 1e-6 < item.min_duration_s) {
        reasons.push_back(
            std::format("hanya {:.1f} dtk, butuh minimal {:.0f} dtk", s.duration_s(), item.min_duration_s));
    }
    if (!orientation_ok(item.orientation, s.orientation)) {
        reasons.push_back(
            std::format("direkam {}, butuh {}", orientation_label(s.orientation), orientation_label(item.orientation)));
    }
    std::string out;
    for (const auto& r : reasons) {
        out += (out.empty() ? "" : "; ") + r;
    }
    return out;
}

std::optional<std::int64_t> date_days(std::string_view date) {
    const auto unix = timestamp_to_unix(std::string(date) + "T00:00:00Z");
    if (!unix) {
        return std::nullopt;
    }
    return *unix / kSecondsPerDay;
}

std::string day_date(const models::Brief& brief, int day) {
    const auto start = date_days(brief.start_date);
    if (!start) {
        return "";
    }
    return unix_to_timestamp((*start + day - 1) * kSecondsPerDay).substr(0, 10);
}

const models::ShotItem* find_item(const models::ShotList& list, const std::string& id) {
    const auto it = std::ranges::find_if(list.items, [&](const models::ShotItem& i) { return i.id == id; });
    return it == list.items.end() ? nullptr : &*it;
}

std::string describe(const models::ShotList& list, const std::string& id) {
    const auto* item = find_item(list, id);
    return item == nullptr ? id : item->description;
}

std::string percent(double part, double whole) {
    return std::format("{:.0f}%", whole <= 0.0 ? 0.0 : kPercent * part / whole);
}

}  // namespace

std::string category_label(models::ShotCategory category) {
    std::string name = json_name(category);
    std::ranges::replace(name, '_', ' ');
    return name;
}

std::string issue_label(models::IssueType type) {
    if (type == models::IssueType::Blurry) {
        return "buram";
    }
    std::string name = json_name(type);
    std::ranges::replace(name, '_', ' ');
    return name;
}

std::string ClassifiedShot::major_problems() const {
    std::string out;
    for (const auto& i : issues) {
        if (i.severity == models::IssueSeverity::Major && i.type != models::IssueType::Vertical &&
            i.type != models::IssueType::TooShort) {
            out += (out.empty() ? "" : ", ") + issue_label(i.type) + " berat";
        }
    }
    return out;
}

std::optional<int> trip_day(const std::optional<std::string>& recorded_at_utc, const models::Brief& brief) {
    if (!recorded_at_utc) {
        return std::nullopt;
    }
    const auto unix = timestamp_to_unix(*recorded_at_utc);
    const auto start = date_days(brief.start_date);
    if (!unix || !start) {
        return std::nullopt;
    }
    const double offset_s = brief.utc_offset_h.value_or(kDefaultUtcOffsetH) * kSecondsPerHour;
    const auto local = *unix + static_cast<std::int64_t>(offset_s);
    // floor division: recordings before 1970 do not exist (camera clocks before 1980 are rejected)
    const auto day = static_cast<int>(local / kSecondsPerDay - *start) + 1;
    return std::clamp(day, 1, std::max(brief.days, 1));
}

std::vector<ClassifiedShot> classify_shots(const models::ClipList& clips, const models::SceneList& scenes,
                                           const models::Transcript* transcript, const models::Brief& brief) {
    std::vector<ClassifiedShot> out;
    out.reserve(scenes.scenes.size());
    for (const auto& scene : scenes.scenes) {
        const auto clip =
            std::ranges::find_if(clips.clips, [&](const models::Clip& c) { return c.id == scene.clip_id; });
        if (clip == clips.clips.end()) {
            continue;
        }
        ClassifiedShot shot;
        shot.scene_id = scene.id;
        shot.clip_id = scene.clip_id;
        shot.clip_name = fs::path(clip->source_path).filename().string();
        shot.start_s = scene.start_s;
        shot.end_s = scene.end_s;
        shot.day = trip_day(clip->recorded_at_corrected ? clip->recorded_at_corrected : clip->recorded_at, brief);
        const bool turned =
            clip->rotation == kQuarterTurn || clip->rotation == kThreeQuarterTurn || clip->rotation == -kQuarterTurn;
        const int w = turned ? clip->height : clip->width;
        const int h = turned ? clip->width : clip->height;
        shot.orientation = h > w ? models::Orientation::Portrait : models::Orientation::Landscape;
        shot.description = scene.description;
        shot.issues = scene.issues;
        if (scene.scores) {
            shot.score = scene.scores->beauty + scene.scores->family + scene.scores->moment;
        }
        if (transcript != nullptr && shot.duration_s() > 0.0) {
            double speech = 0.0;
            for (const auto& ct : transcript->clips) {
                if (ct.clip_id != scene.clip_id) {
                    continue;
                }
                for (const auto& seg : ct.segments) {
                    speech += std::max(0.0, std::min(seg.end_s, scene.end_s) - std::max(seg.start_s, scene.start_s));
                }
            }
            shot.speech_share = std::min(1.0, speech / shot.duration_s());
        }
        shot.category = scene.category;
        if (!shot.category && shot.speech_share >= kTalkingShare) {
            shot.category = models::ShotCategory::TalkingHead;
        }
        out.push_back(std::move(shot));
    }
    return out;
}

Result<MatchSummary> match_shots(models::ShotList& list, const std::vector<ClassifiedShot>& shots,
                                 const MatchChooser& choose) {
    MatchSummary summary;
    std::set<int> days;
    for (const auto& s : shots) {
        if (s.day) {
            days.insert(*s.day);
        }
    }
    summary.days_with_footage.assign(days.begin(), days.end());

    std::vector<std::size_t> order(list.items.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        const auto& x = list.items[a];
        const auto& y = list.items[b];
        if (priority_rank(x.priority) != priority_rank(y.priority)) {
            return priority_rank(x.priority) < priority_rank(y.priority);
        }
        return x.day < y.day;
    });

    std::set<std::string> used;
    for (const std::size_t index : order) {
        auto& item = list.items[index];
        item.status = models::ShotStatus::Pending;
        item.matched_clips.clear();
        item.match_reason.reset();

        std::vector<const ClassifiedShot*> good;
        std::vector<const ClassifiedShot*> poor;
        for (const auto& s : shots) {
            if (!s.category || !compatible(item.category, *s.category) || used.contains(s.scene_id) ||
                (s.day && *s.day != item.day)) {
                continue;
            }
            (shortcoming(item, s).empty() ? good : poor).push_back(&s);
        }
        const auto better = [](const ClassifiedShot* a, const ClassifiedShot* b) {
            if (a->score != b->score) {
                return a->score > b->score;
            }
            return a->duration_s() > b->duration_s();
        };
        std::ranges::stable_sort(good, better);
        std::ranges::stable_sort(poor, better);

        if (!good.empty()) {
            const ClassifiedShot* chosen = good.front();
            if (choose) {
                if (good.size() > kMaxMatchCandidates) {
                    good.resize(kMaxMatchCandidates);
                }
                auto choice = choose(item, good);
                if (!choice) {
                    return tl::unexpected(choice.error());
                }
                ++summary.used_choices;
                if (!choice->scene_id) {
                    item.match_reason =
                        choice->reason.empty()
                            ? std::string("Ada scene sejenis, tetapi isinya tidak cocok dengan shot ini.")
                            : choice->reason;
                    continue;
                }
                const auto picked = std::ranges::find_if(
                    good, [&](const ClassifiedShot* s) { return s->scene_id == *choice->scene_id; });
                if (picked != good.end()) {
                    chosen = *picked;
                }
            }
            item.status = models::ShotStatus::Done;
            item.matched_clips = {chosen->clip_id};
            item.match_reason = where(*chosen);
            used.insert(chosen->scene_id);
            continue;
        }
        if (!poor.empty()) {
            const ClassifiedShot* best = poor.front();
            item.status = models::ShotStatus::Retake;
            item.matched_clips = {best->clip_id};
            item.match_reason = where(*best) + ": " + shortcoming(item, *best);
        }
    }
    return summary;
}

std::map<std::string, models::CategoryStat> shot_stats(const std::vector<ClassifiedShot>& shots) {
    std::map<std::string, models::CategoryStat> stats;
    for (const auto& s : shots) {
        if (!s.category || !s.usable()) {
            continue;
        }
        auto& stat = stats[json_name(*s.category)];
        ++stat.count;
        stat.seconds += s.duration_s();
    }
    return stats;
}

std::vector<std::string> shot_imbalance(const std::vector<ClassifiedShot>& shots, const ShotBalance& balance,
                                        const std::vector<int>& days_with_footage) {
    std::vector<std::string> out;
    const auto stats = shot_stats(shots);
    double total = 0.0;
    for (const auto& [name, stat] : stats) {
        total += stat.seconds;
    }
    if (total <= 0.0) {
        return out;
    }
    for (const auto& [name, min_share] : balance.min_share) {
        const auto it = stats.find(name);
        const double seconds = it == stats.end() ? 0.0 : it->second.seconds;
        if (seconds / total + 1e-9 < min_share) {
            std::string label = name;
            std::ranges::replace(label, '_', ' ');
            std::string hint;
            if (name == "reaksi") {
                hint = " Rekam lebih banyak ekspresi dan reaksi anak.";
            } else if (name == "detail") {
                hint = " Tambah close-up benda dan suasana (B-roll).";
            } else if (name == "establishing") {
                hint = " Rekam pemandangan luas setiap tiba di tempat baru.";
            }
            out.push_back(std::format("Shot {} baru {} dari footage yang layak (target minimal {}).{}", label,
                                      percent(seconds, total), percent(min_share, 1.0), hint));
        }
    }
    for (const int day : days_with_footage) {
        for (const auto category : balance.per_day) {
            const bool found = std::ranges::any_of(
                shots, [&](const ClassifiedShot& s) { return s.day == day && s.category == category && s.usable(); });
            if (!found) {
                out.push_back(std::format("Hari ke-{} belum ada shot {} yang layak.", day, category_label(category)));
            }
        }
    }
    return out;
}

models::GapReport build_gap_report(const models::ShotList& list, const MatchSummary& match,
                                   const std::vector<ClassifiedShot>& shots, const ShotBalance& balance,
                                   const models::Brief& brief, const std::string& created_at) {
    models::GapReport report;
    report.created_at = created_at;
    report.shotlist_revision = list.revision;
    report.days_with_footage = match.days_with_footage;
    const int last_day = match.days_with_footage.empty() ? 0 : match.days_with_footage.back();
    const bool any_known_day = last_day > 0;
    if (!any_known_day && shots.empty()) {
        report.next_day = 1;
    } else if (any_known_day && last_day < brief.days) {
        report.next_day = last_day + 1;
    }

    int required = 0;
    int required_done = 0;
    for (const auto& item : list.items) {
        const bool evaluated = !any_known_day ? !shots.empty() : item.day <= last_day;
        switch (item.status) {
        case models::ShotStatus::Done:
            report.fulfilled.push_back(item.id);
            break;
        case models::ShotStatus::Retake:
            report.retake.push_back({item.id, item.match_reason.value_or("kualitas belum cukup")});
            break;
        case models::ShotStatus::Pending:
            (evaluated ? report.missing : report.upcoming).push_back(item.id);
            break;
        }
        if (item.checked && item.status != models::ShotStatus::Done) {
            report.checked_not_found.push_back(item.id);
        }
        if (evaluated && item.priority == models::ShotPriority::Required) {
            ++required;
            required_done += item.status == models::ShotStatus::Done ? 1 : 0;
        }
    }
    report.stats = shot_stats(shots);
    report.imbalance = shot_imbalance(shots, balance, match.days_with_footage);

    if (shots.empty()) {
        report.summary = "Belum ada scene yang dianalisis. Jalankan Impor footage, Transkripsi, dan Analisis dulu.";
    } else {
        std::string days = "semua footage";
        if (any_known_day) {
            days = last_day == 1 ? std::string("hari ke-1") : std::format("hari 1–{}", last_day);
        }
        report.summary =
            std::format("Shot wajib terpenuhi {} dari {} ({}) untuk {}. {} perlu diulang, {} belum ada.", required_done,
                        required, percent(required_done, required), days, report.retake.size(), report.missing.size());
    }

    // Rule-based suggestions: retakes and missing required shots first, then balance, then
    // the plan for the next day.
    std::vector<std::string>& s = report.suggestions;
    for (const auto& r : report.retake) {
        const auto* item = find_item(list, r.item_id);
        if (item != nullptr && item->priority == models::ShotPriority::Required && s.size() < kMaxSuggestions) {
            s.push_back(std::format("Ulangi \"{}\": {}.", item->description, r.reason));
        }
    }
    for (const auto& id : report.missing) {
        const auto* item = find_item(list, id);
        if (item != nullptr && item->priority == models::ShotPriority::Required && s.size() < kMaxSuggestions) {
            s.push_back(std::format("Belum ada \"{}\" (hari ke-{}).{}", item->description, item->day,
                                    item->tips.empty() ? "" : " Tips: " + item->tips));
        }
    }
    for (std::size_t i = 0; i < report.imbalance.size() && i < kImbalanceSuggestions && s.size() < kMaxSuggestions;
         ++i) {
        s.push_back(report.imbalance[i]);
    }
    if (report.next_day && s.size() < kMaxSuggestions) {
        std::vector<const models::ShotItem*> tomorrow;
        for (const auto& item : list.items) {
            if (item.day == *report.next_day && item.priority == models::ShotPriority::Required) {
                tomorrow.push_back(&item);
            }
        }
        if (!tomorrow.empty()) {
            s.push_back(std::format("Hari ke-{}: {} shot wajib, mulai dari \"{}\".", *report.next_day, tomorrow.size(),
                                    tomorrow.front()->description));
        }
    }
    if (s.empty()) {
        s.emplace_back(shots.empty() ? "Analisis footage dulu, lalu jalankan evaluasi lagi."
                                     : "Footage sejauh ini lengkap. Nikmati sisa liburannya.");
    }
    return report;
}

std::string gap_report_markdown(const models::GapReport& report, const models::ShotList& list,
                                const models::Brief& brief) {
    std::string md = "# Laporan kekurangan footage: " + brief.destination + "\n\n";
    md += report.summary + "\n\n";
    const auto section = [&](std::string_view title, const std::vector<std::string>& lines) {
        if (lines.empty()) {
            return;
        }
        md += "## " + std::string(title) + "\n\n";
        for (const auto& l : lines) {
            md += "- " + l + "\n";
        }
        md += "\n";
    };
    section(report.next_day ? std::format("Saran untuk hari ke-{}", *report.next_day) : std::string("Saran"),
            report.suggestions);
    std::vector<std::string> lines;
    lines.reserve(report.retake.size());
    for (const auto& r : report.retake) {
        lines.push_back(describe(list, r.item_id) + ": " + r.reason);
    }
    section("Perlu diulang", lines);
    const auto described = [&](const std::vector<std::string>& ids) {
        std::vector<std::string> out;
        out.reserve(ids.size());
        for (const auto& id : ids) {
            const auto* item = find_item(list, id);
            out.push_back(item == nullptr ? id
                                          : std::format("{} (hari ke-{}, {})", item->description, item->day,
                                                        json_name(item->priority)));
        }
        return out;
    };
    section("Belum ada", described(report.missing));
    section("Dicentang di lokasi, belum ditemukan di footage", described(report.checked_not_found));
    section("Keseimbangan jenis shot", report.imbalance);
    lines.clear();
    for (const auto& id : report.fulfilled) {
        const auto* item = find_item(list, id);
        lines.push_back(item == nullptr ? id : item->description + " — " + item->match_reason.value_or(""));
    }
    section("Sudah ada", lines);
    if (!report.stats.empty()) {
        md += "## Scene layak per jenis shot\n\n| Jenis | Jumlah | Detik |\n| --- | --- | --- |\n";
        for (const auto& [name, stat] : report.stats) {
            std::string label = name;
            std::ranges::replace(label, '_', ' ');
            md += std::format("| {} | {} | {:.0f} |\n", label, stat.count, stat.seconds);
        }
        md += "\n";
    }
    return md;
}

std::string shot_list_markdown(const models::ShotList& list, const models::Brief& brief) {
    std::string md =
        std::format("# Shot list: {}\n\n{} hari mulai {}.\n\n", brief.destination, brief.days, brief.start_date);
    for (const auto& w : list.warnings) {
        md += "> " + w + "\n\n";
    }
    int day = 0;
    for (const auto& item : list.items) {
        if (item.day != day) {
            day = item.day;
            const auto date = day_date(brief, day);
            md += std::format("{}## Hari ke-{}{}\n\n", day == list.items.front().day ? "" : "\n", day,
                              date.empty() ? "" : " (" + date + ")");
        }
        md += std::format("- [{}] **{}** · {} · {} (min. {:.0f} dtk, {})", item.checked ? "x" : " ",
                          json_name(item.priority), category_label(item.category), item.description,
                          item.min_duration_s, orientation_label(item.orientation));
        if (!item.tips.empty()) {
            md += "\n  Tips: " + item.tips;
        }
        if (item.note && !item.note->empty()) {
            md += "\n  Catatan: " + *item.note;
        }
        md += "\n";
    }
    const auto list_section = [&](std::string_view title, const std::vector<std::string>& lines) {
        if (lines.empty()) {
            return;
        }
        md += "\n## " + std::string(title) + "\n\n";
        for (const auto& l : lines) {
            md += "- " + l + "\n";
        }
    };
    list_section("Tips teknis", list.tech_tips);
    list_section("Keselamatan", list.safety);
    return md;
}

std::map<std::string, double> used_seconds(const models::EditPlan& plan, const models::SceneList& scenes) {
    std::map<std::string, double> used;
    for (const auto& section : plan.sections) {
        for (const auto& seg : section.segments) {
            if (seg.kind != models::SegmentKind::Clip) {
                continue;
            }
            for (const auto& scene : scenes.scenes) {
                if (scene.clip_id != seg.clip_id || !scene.category) {
                    continue;
                }
                const double overlap = std::min(seg.end_s, scene.end_s) - std::max(seg.start_s, scene.start_s);
                if (overlap > 0.0) {
                    used[json_name(*scene.category)] += overlap;
                }
            }
        }
    }
    return used;
}

std::string history_summary(const models::ShotHistory& history, models::Theme theme, std::size_t last) {
    std::vector<const models::ShotHistoryEntry*> entries;
    for (const auto& v : history.videos) {
        if (v.theme == theme) {
            entries.push_back(&v);
        }
    }
    if (entries.empty()) {
        return "(belum ada video sebelumnya dengan tema ini)";
    }
    if (entries.size() > last) {
        entries.erase(entries.begin(), entries.end() - static_cast<std::ptrdiff_t>(last));
    }
    std::map<std::string, double> used;
    double total = 0.0;
    int required = 0;
    int fulfilled = 0;
    for (const auto* e : entries) {
        for (const auto& [name, seconds] : e->used_s) {
            used[name] += seconds;
            total += seconds;
        }
        required += e->required_total;
        fulfilled += e->required_fulfilled;
    }
    std::vector<std::pair<std::string, double>> ranked(used.begin(), used.end());
    std::ranges::sort(ranked, [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string parts;
    for (const auto& [name, seconds] : ranked) {
        std::string label = name;
        std::ranges::replace(label, '_', ' ');
        parts += (parts.empty() ? "" : ", ") + label + " " + percent(seconds, total);
    }
    std::string out = std::format("Dari {} video terakhir bertema ini, edit final memakai: {}.", entries.size(),
                                  parts.empty() ? std::string("(tidak tercatat)") : parts);
    if (required > 0) {
        out += std::format(" Shot wajib terpenuhi rata-rata {}.", percent(fulfilled, required));
    }
    return out;
}

}  // namespace tc
