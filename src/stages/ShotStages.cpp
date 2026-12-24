#include "stages/ShotStages.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <limits>
#include <map>
#include <set>

#include "core/Document.hpp"
#include "core/FileLock.hpp"
#include "core/Format.hpp"
#include "core/JsonFile.hpp"
#include "core/ProjectStore.hpp"
#include "core/Sha256.hpp"
#include "core/ShotEvaluation.hpp"
#include "core/ShotListRules.hpp"
#include "core/ShotSync.hpp"
#include "core/ShotTemplate.hpp"
#include "core/TimeUtil.hpp"
#include "services/SunCalc.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kTemplateShare = 10.0;
constexpr double kFull = 100.0;
constexpr double kClassifyShare = 20.0;
constexpr double kMatchShare = 70.0;
constexpr int kMaxTripDays = 60;
constexpr double kMinUtcOffset = -12.0;
constexpr double kMaxUtcOffset = 14.0;
constexpr std::string_view kShotListLock = "shotlist.lock";
constexpr double kAddedShotSeconds = 4.0;

template <class T>
fs::path file_of(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<T>::file_name);
}

std::string json_name(const auto& value) {
    return nlohmann::json(value).template get<std::string>();
}

std::string join(const std::vector<std::string>& items, std::string_view separator = ", ",
                 std::string_view empty = "(tidak ada)") {
    std::string out;
    for (const auto& i : items) {
        out += (out.empty() ? "" : std::string(separator)) + i;
    }
    return out.empty() ? std::string(empty) : out;
}

std::string lines(const std::vector<std::string>& items) {
    return join(items, "\n", "(tidak ada)");
}

std::vector<std::string> section_order(const Paths& paths, const models::Project& project) {
    std::vector<std::string> out;
    if (auto format = load_format(paths, project.format)) {
        for (const auto& s : format->sections) {
            out.push_back(s.id);
        }
    }
    return out;
}

std::string members_text(const models::Brief& brief) {
    std::vector<std::string> out;
    out.reserve(brief.members.size());
    for (const auto& m : brief.members) {  // roles only: names never go into a prompt
        out.push_back(m.age ? std::format("{} ({} th)", m.role, *m.age) : m.role);
    }
    return join(out);
}

// Compact on purpose: every token costs time on a CPU-only Ollama.
std::string template_lines(const models::ShotList& list) {
    std::string out;
    for (const auto& i : list.items) {
        out += std::format("{} | {} | {} | {}\n", i.id, json_name(i.priority), json_name(i.category), i.description);
    }
    return out;
}

std::string slug(std::string_view text) {
    std::string out;
    for (const unsigned char c : text) {
        if (std::isalnum(c) != 0) {
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    constexpr std::size_t kMaxSlug = 24;
    if (out.size() > kMaxSlug) {  // cut at a word boundary when there is one
        const auto cut = out.rfind('_', kMaxSlug);
        out.resize(cut == std::string::npos || cut == 0 ? kMaxSlug : cut);
    }
    while (!out.empty() && out.back() == '_') {
        out.pop_back();
    }
    return out.empty() ? std::string("shot") : out;
}

// Applies the LLM's changes to the template list: rewritten descriptions/tips, removed items and
// new items (ids "h<day>-<words of the description>"). Changes it cannot apply become issues that
// are sent back to the LLM.
models::ShotList apply_plan_answer(const nlohmann::json& answer, const models::ShotList& base,
                                   const models::Brief& brief, std::vector<ShotIssue>& issues) {
    models::ShotList list = base;
    std::set<std::string> removed;
    for (const auto& c : answer.at("changes")) {
        const auto id = c.at("id").get<std::string>();
        const auto it = std::ranges::find_if(list.items, [&](const models::ShotItem& i) { return i.id == id; });
        if (it == list.items.end()) {
            issues.push_back({true, id, "Shot " + id + " tidak ada di daftar; pakai id persis seperti di daftar."});
            continue;
        }
        if (c.value("remove", false)) {
            if (it->priority == models::ShotPriority::Required) {
                issues.push_back({true, id, "Shot " + id + " wajib dan tidak boleh dihapus."});
            } else {
                removed.insert(id);
            }
            continue;
        }
        if (c.contains("description")) {
            it->description = c.at("description").get<std::string>();
        }
        if (c.contains("tips")) {
            it->tips = c.at("tips").get<std::string>();
        }
    }
    std::erase_if(list.items, [&](const models::ShotItem& i) { return removed.contains(i.id); });
    std::set<std::string> ids;
    for (const auto& i : list.items) {
        ids.insert(i.id);
    }
    const bool casual = brief.trip_type == models::TripType::Casual;
    for (const auto& a : answer.at("added")) {
        models::ShotItem item;
        item.day = a.at("day").get<int>();
        item.story_section = "spot";
        item.category = a.at("category").get<models::ShotCategory>();
        item.priority = a.at("priority").get<models::ShotPriority>();
        item.min_duration_s = kAddedShotSeconds;
        item.orientation = casual ? models::Orientation::Portrait : models::Orientation::Landscape;
        item.description = a.at("description").get<std::string>();
        item.tips = a.at("tips").get<std::string>();
        const std::string stem = std::format("h{}-{}", item.day, slug(item.description));
        item.id = stem;
        for (int n = 2; !ids.insert(item.id).second; ++n) {
            item.id = std::format("{}-{}", stem, n);
        }
        list.items.push_back(std::move(item));
    }
    std::ranges::stable_sort(list.items, {}, &models::ShotItem::day);
    return list;
}

// Shots the project's formats ask for (e.g. vertical moments for Shorts), once in the trip.
void add_format_shots(models::ShotList& list, const Paths& paths, const models::Project& project,
                      const models::Brief& brief, const std::vector<std::string>& sections) {
    std::vector<std::string> formats{project.format};
    formats.insert(formats.end(), project.extra_formats.begin(), project.extra_formats.end());
    const auto days = template_days("sekali", brief.days);
    const int day = days.empty() ? 1 : days.front();
    std::string section = sections.empty() ? std::string("spot") : sections[sections.size() / 2];
    if (std::ranges::find(sections, "spot") != sections.end()) {
        section = "spot";
    }
    const bool casual = brief.trip_type == models::TripType::Casual;
    for (const auto& id : formats) {
        auto format = load_format(paths, id);
        if (!format) {
            continue;  // a broken format is reported by the plan stage
        }
        for (const auto& shot : format->extra_shots) {
            const auto item_id = std::format("h{}-{}", day, shot.id);
            if (std::ranges::any_of(list.items, [&](const models::ShotItem& i) { return i.id == item_id; })) {
                continue;
            }
            models::ShotItem item;
            item.id = item_id;
            item.day = day;
            item.story_section = section;
            item.category = shot.category;
            item.priority = models::ShotPriority::Good;
            item.min_duration_s = 3.0;  // NOLINT(readability-magic-numbers)
            item.orientation =
                casual ? models::Orientation::Portrait : shot.orientation.value_or(models::Orientation::Landscape);
            item.description = shot.description;
            item.tips = shot.tips;
            list.items.push_back(std::move(item));
        }
    }
    std::ranges::stable_sort(list.items, {}, &models::ShotItem::day);
}

std::string window_text(const std::optional<SunWindow>& w) {
    return w ? clock_text(w->start_min) + "–" + clock_text(w->end_min) : std::string();
}

// Sun times for every trip day at the brief's location (offline NOAA calculator).
std::vector<models::DaySun> trip_sun(const models::Brief& brief, double lat, double lon) {
    std::vector<models::DaySun> out;
    SunQuery q{lat, lon, 2000, 1, 1, brief.utc_offset_h.value_or(kDefaultUtcOffsetH)};
    if (!set_query_date(q, brief.start_date)) {
        return out;
    }
    using namespace std::chrono;
    const sys_days first{year{q.year} / month{static_cast<unsigned>(q.month)} / day{static_cast<unsigned>(q.day)}};
    for (int d = 1; d <= brief.days; ++d) {
        const year_month_day date{first + days{d - 1}};
        q.year = static_cast<int>(date.year());
        q.month = static_cast<int>(static_cast<unsigned>(date.month()));
        q.day = static_cast<int>(static_cast<unsigned>(date.day()));
        auto t = sun_times(q);
        if (!t) {
            break;
        }
        models::DaySun ds;
        ds.day = d;
        ds.date = std::format("{:04}-{:02}-{:02}", q.year, q.month, q.day);
        if (const auto rise = t->sunrise_min) {
            ds.sunrise = clock_text(*rise);
        }
        if (const auto set = t->sunset_min) {
            ds.sunset = clock_text(*set);
        }
        ds.golden_morning = window_text(t->golden_morning);
        ds.golden_evening = window_text(t->golden_evening);
        ds.blue_morning = window_text(t->blue_morning);
        ds.blue_evening = window_text(t->blue_evening);
        out.push_back(std::move(ds));
    }
    return out;
}

Result<models::Project> project_of(const Paths& paths, const std::string& project) {
    return load_project(paths, project);
}

}  // namespace

// ---------------------------------------------------------------- brief & list files

Result<models::Brief> load_brief(const Paths& paths, const std::string& project) {
    auto brief = load_document<models::Brief>(file_of<models::Brief>(paths, project));
    if (!brief && brief.error().code == ErrorCode::NotFound) {
        return make_error(ErrorCode::NotFound,
                          "Brief trip untuk proyek " + project +
                              " belum diisi. Isi di halaman Rencana Rekam, atau: travelcut shotlist " + project +
                              " --brief brief.yaml (contoh isi: travelcut shotlist --contoh-brief)");
    }
    return brief;
}

Result<models::Brief> save_brief(const Paths& paths, const std::string& project, models::Brief brief) {
    auto p = project_of(paths, project);
    if (!p) {
        return tl::unexpected(p.error());
    }
    if (brief.destination.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Isi tujuan trip.");
    }
    if (brief.days < 1 || brief.days > kMaxTripDays) {
        return make_error(ErrorCode::InvalidArgument, std::format("Lama trip harus 1–{} hari.", kMaxTripDays));
    }
    if (!timestamp_to_unix(brief.start_date + "T00:00:00Z")) {
        return make_error(ErrorCode::InvalidArgument, "Tanggal mulai harus berbentuk TTTT-BB-HH, misalnya 2026-07-10.");
    }
    if (brief.utc_offset_h && (*brief.utc_offset_h < kMinUtcOffset || *brief.utc_offset_h > kMaxUtcOffset)) {
        return make_error(ErrorCode::InvalidArgument, "Zona waktu tidak valid. Pilih WIB (7), WITA (8), atau WIT (9).");
    }
    if (brief.members.empty()) {
        return make_error(ErrorCode::InvalidArgument,
                          "Isi minimal satu anggota keluarga beserta perannya (misalnya Ayah, Kakak).");
    }
    for (const auto& m : brief.members) {
        if (m.name.empty() || m.role.empty()) {
            return make_error(ErrorCode::InvalidArgument, "Setiap anggota keluarga perlu nama dan peran.");
        }
    }
    if (!brief.subtypes.empty()) {
        auto tpl = load_shot_template(paths, theme_id(p->theme));
        if (!tpl) {
            return tl::unexpected(tpl.error());
        }
        if (auto chosen = select_subtypes(*tpl, brief); !chosen) {
            return tl::unexpected(chosen.error());
        }
    }
    if (auto saved = save_document(file_of<models::Brief>(paths, project), brief); !saved) {
        return tl::unexpected(saved.error());
    }
    return brief;
}

std::string brief_hash(const models::Brief& brief) {
    nlohmann::json j = brief;
    j.erase("schema_version");
    return sha256_hex(j.dump()).substr(0, 16);
}

Result<models::ShotList> load_shot_list(const Paths& paths, const std::string& project) {
    auto list = load_document<models::ShotList>(file_of<models::ShotList>(paths, project));
    if (!list && list.error().code == ErrorCode::NotFound) {
        return make_error(ErrorCode::NotFound, "Shot list proyek " + project +
                                                   " belum dibuat. Buat di halaman Rencana Rekam, atau: travelcut "
                                                   "shotlist " +
                                                   project);
    }
    return list;
}

Result<models::ShotList> update_shot_list(const Paths& paths, const std::string& project,
                                          const std::function<Result<void>(models::ShotList&)>& change) {
    std::error_code ec;
    fs::create_directories(paths.project_dir(project), ec);
    auto lock = FileLock::lock(paths.project_file(project, kShotListLock), std::stop_token{}, [] {});
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    auto list = load_shot_list(paths, project);
    if (!list) {
        return tl::unexpected(list.error());
    }
    if (auto changed = change(*list); !changed) {
        return tl::unexpected(changed.error());
    }
    if (auto saved = save_document(file_of<models::ShotList>(paths, project), *list); !saved) {
        return tl::unexpected(saved.error());
    }
    return list;
}

Result<OfflineSync> sync_offline_changes(const Paths& paths, const std::string& project,
                                         const std::vector<ShotChange>& changes) {
    SyncResult result;
    auto list = update_shot_list(paths, project, [&](models::ShotList& l) -> Result<void> {
        auto synced = sync_shot_changes(l, changes, now_iso8601_utc());
        if (!synced) {
            return tl::unexpected(synced.error());
        }
        result = std::move(*synced);
        return {};
    });
    if (!list) {
        return tl::unexpected(list.error());
    }
    return OfflineSync{std::move(*list), std::move(result)};
}

Result<models::ShotList> save_edited_shot_list(const Paths& paths, const std::string& project, models::ShotList list,
                                               int expected_revision) {
    auto brief = load_brief(paths, project);
    if (!brief) {
        return tl::unexpected(brief.error());
    }
    auto p = project_of(paths, project);
    if (!p) {
        return tl::unexpected(p.error());
    }
    auto tpl = load_shot_template(paths, list.template_id.empty() ? theme_id(p->theme) : list.template_id);
    if (!tpl) {
        return tl::unexpected(tpl.error());
    }
    if (const auto issues = validate_shot_list(list, *brief, *tpl); has_errors(issues)) {
        return make_error(ErrorCode::Validation, "Shot list belum bisa disimpan:\n" + describe_issues(issues));
    }
    return update_shot_list(paths, project, [&](models::ShotList& current) -> Result<void> {
        if (current.revision != expected_revision) {
            return make_error(ErrorCode::Conflict,
                              std::format("Shot list sudah diubah di perangkat lain (versi {}, Anda mengubah versi "
                                          "{}). Muat ulang lalu ulangi perubahan.",
                                          current.revision, expected_revision));
        }
        list.revision = current.revision + 1;
        list.updated_at = now_iso8601_utc();
        current = std::move(list);
        return {};
    });
}

// ---------------------------------------------------------------- ShotPlanStage

bool ShotPlanStage::is_complete(const StageContext& ctx) const {
    auto brief = load_document<models::Brief>(file_of<models::Brief>(ctx.paths, ctx.project));
    auto list = load_document<models::ShotList>(file_of<models::ShotList>(ctx.paths, ctx.project));
    return brief && list && list->brief_hash == brief_hash(*brief);
}

Result<void> ShotPlanStage::run(StageContext& ctx) {
    auto project = project_of(ctx.paths, ctx.project);
    if (!project) {
        return tl::unexpected(project.error());
    }
    auto brief = load_brief(ctx.paths, ctx.project);
    if (!brief) {
        return tl::unexpected(brief.error());
    }
    auto tpl = load_shot_template(ctx.paths, theme_id(project->theme));
    if (!tpl) {
        return tl::unexpected(tpl.error());
    }
    auto subtypes = select_subtypes(*tpl, *brief);
    if (!subtypes) {
        return tl::unexpected(subtypes.error());
    }
    ctx.report(name(), 0.0, "Memilih template " + tpl->name);
    const auto sections = section_order(ctx.paths, *project);
    models::ShotList list = expand_template(*tpl, *subtypes, *brief, sections);
    add_format_shots(list, ctx.paths, *project, *brief, sections);
    std::optional<models::Location> place;
    if (brief->location_id) {
        if (auto library = load_document<models::LocationLibrary>(ctx.paths.locations_file())) {
            const auto it = std::ranges::find_if(
                library->locations, [&](const models::Location& l) { return l.id == *brief->location_id; });
            if (it != library->locations.end()) {
                place = *it;
            }
        }
    }
    ctx.log.info("Shot list dari template {} (sub-tipe: {}): {} shot", tpl->id, join(*subtypes), list.items.size());

    if (use_ai_) {
        auto provider = llm_(kShotPlanTask);
        std::string failure;
        if (!provider) {
            failure = provider.error().message;
        } else {
            auto history = load_document<models::ShotHistory>(ctx.paths.shot_history_file());
            std::string best_time = tpl->best_time;
            for (const auto& s : *subtypes) {
                if (const auto& t = tpl->subtypes.at(s).best_time; !t.empty()) {
                    best_time += " " + tpl->subtypes.at(s).name + ": " + t;
                }
            }
            std::string categories;
            for (const auto c :
                 {models::ShotCategory::Establishing, models::ShotCategory::Detail, models::ShotCategory::Reaction,
                  models::ShotCategory::TalkingHead, models::ShotCategory::Travel, models::ShotCategory::Food,
                  models::ShotCategory::Transition, models::ShotCategory::Timelapse, models::ShotCategory::Drone,
                  models::ShotCategory::Closing}) {
                categories += (categories.empty() ? "" : ", ") + json_name(c);
            }
            std::map<std::string, std::string> values = {
                {"days", std::to_string(brief->days)},
                {"destination", brief->destination},
                {"trip_type", brief->trip_type == models::TripType::Casual ? "santai (Shorts saja)" : "syuting penuh"},
                {"members", members_text(*brief)},
                {"activities", join(brief->activities)},
                {"equipment", join(brief->equipment)},
                {"location_notes", brief->location_notes.empty() ? std::string("(tidak ada)") : brief->location_notes},
                {"theme", tpl->name},
                {"subtypes", join(*subtypes)},
                {"best_time", best_time.empty() ? std::string("(tidak ada)") : best_time},
                {"categories", categories},
                {"history", history ? history_summary(*history, project->theme)
                                    : std::string("(belum ada video sebelumnya dengan tema ini)")},
                {"template", template_lines(list)},
                {"feedback", ""}};
            std::size_t best_errors = std::numeric_limits<std::size_t>::max();
            std::optional<models::ShotList> best;
            std::vector<ShotIssue> best_issues;
            std::string problems;  // of the previous answer
            for (int attempt = 0; attempt <= kMaxShotRepairs; ++attempt) {
                if (ctx.stop.stop_requested()) {
                    return make_error(ErrorCode::Cancelled, "Pembuatan shot list dibatalkan.");
                }
                ctx.report(name(), kTemplateShare + (kFull - kTemplateShare) * attempt / (kMaxShotRepairs + 1),
                           attempt == 0 ? std::string("AI menyesuaikan shot list dengan brief")
                                        : std::format("Memperbaiki shot list ({}/{})", attempt, kMaxShotRepairs));
                auto request = build_llm_request(kShotPlanTask, "shot_plan", values);
                if (!request) {
                    return tl::unexpected(request.error());
                }
                request->problems = problems;
                auto answer = request_json(**provider, *request, ctx.stop);
                if (!answer) {
                    if (answer.error().code == ErrorCode::Cancelled) {
                        return tl::unexpected(answer.error());
                    }
                    failure = answer.error().message;
                    break;
                }
                std::vector<ShotIssue> issues;
                auto draft = apply_plan_answer(answer->value, list, *brief, issues);
                draft.generated_by = answer->generated_by;
                for (auto& i : validate_shot_list(draft, *brief, *tpl)) {
                    issues.push_back(std::move(i));
                }
                const auto errors =
                    static_cast<std::size_t>(std::ranges::count_if(issues, [](const ShotIssue& i) { return i.error; }));
                ctx.log.info("Shot list AI percobaan {}: {} shot, {} masalah", attempt + 1, draft.items.size(), errors);
                if (errors < best_errors) {
                    best = draft;
                    best_errors = errors;
                    best_issues = issues;
                }
                if (errors == 0) {
                    break;
                }
                problems = describe_issues(issues);
                values["feedback"] = "\nJawaban sebelumnya (JSON):\n" + answer->value.dump() +
                                     "\n\nMasalah yang harus diperbaiki:\n" + problems +
                                     "\nKirim ulang SEMUA perubahan (changes dan added) tanpa masalah di atas.";
            }
            if (best && best_errors == 0) {
                list = std::move(best).value_or(models::ShotList{});
                for (const auto& i : best_issues) {
                    list.warnings.push_back(i.message);
                }
            } else if (best) {
                failure = std::format("jawabannya masih punya {} masalah", best_errors);
                ctx.log.warn("Masalah shot list AI:\n{}", describe_issues(best_issues));
            }
        }
        if (!failure.empty()) {
            ctx.log.warn("AI tidak dipakai untuk shot list: {}", failure);
            list.warnings.push_back("AI belum berhasil menyesuaikan shot list (" + failure +
                                    "), jadi dipakai shot list dari template. Cek Ollama dengan: travelcut doctor, "
                                    "lalu buat ulang shot list jika ingin versi AI.");
        }
    }

    list.brief_hash = brief_hash(*brief);
    if (place) {
        list.location_name = place->name;
        if (place->latitude && place->longitude) {
            list.sun = trip_sun(*brief, *place->latitude, *place->longitude);
        }
    }
    const auto file = file_of<models::ShotList>(ctx.paths, ctx.project);
    auto lock = FileLock::lock(ctx.paths.project_file(ctx.project, kShotListLock), ctx.stop, [] {});
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    if (auto previous = load_document<models::ShotList>(file)) {
        carry_over_checks(*previous, list);
        list.revision = previous->revision + 1;
        if (auto kept = save_document(ctx.paths.project_file(ctx.project, kPreviousShotList), *previous); !kept) {
            return tl::unexpected(kept.error());
        }
    }
    list.updated_at = now_iso8601_utc();
    if (auto saved = save_document(file, list); !saved) {
        return tl::unexpected(saved.error());
    }
    ctx.report(name(), kFull, std::format("Shot list siap: {} shot untuk {} hari", list.items.size(), brief->days));
    return {};
}

// ---------------------------------------------------------------- GapStage

bool GapStage::is_complete(const StageContext& ctx) const {
    auto report = load_document<models::GapReport>(file_of<models::GapReport>(ctx.paths, ctx.project));
    auto list = load_document<models::ShotList>(file_of<models::ShotList>(ctx.paths, ctx.project));
    std::error_code ec;
    const auto scenes_time = fs::last_write_time(file_of<models::SceneList>(ctx.paths, ctx.project), ec);
    const auto report_time = fs::last_write_time(file_of<models::GapReport>(ctx.paths, ctx.project), ec);
    return report && list && !ec && report_time >= scenes_time && report->shotlist_revision == list->revision;
}

Result<void> GapStage::run(StageContext& ctx) {
    auto project = project_of(ctx.paths, ctx.project);
    if (!project) {
        return tl::unexpected(project.error());
    }
    auto brief = load_brief(ctx.paths, ctx.project);
    if (!brief) {
        return tl::unexpected(brief.error());
    }
    auto list = load_shot_list(ctx.paths, ctx.project);
    if (!list) {
        return tl::unexpected(list.error());
    }
    auto clips = load_document<models::ClipList>(file_of<models::ClipList>(ctx.paths, ctx.project));
    auto scenes = load_document<models::SceneList>(file_of<models::SceneList>(ctx.paths, ctx.project));
    if (!clips || !scenes) {
        const auto& e = !clips ? clips.error() : scenes.error();
        if (e.code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound, "Footage belum dianalisis. Jalankan dulu: travelcut run " +
                                                       ctx.project + " --to analyze (atau di halaman Pipeline).");
        }
        return tl::unexpected(e);
    }
    auto transcript = load_document<models::Transcript>(file_of<models::Transcript>(ctx.paths, ctx.project));
    auto tpl = load_shot_template(ctx.paths, list->template_id.empty() ? theme_id(project->theme) : list->template_id);
    if (!tpl) {
        return tl::unexpected(tpl.error());
    }

    ctx.report(name(), 0.0, "Mengelompokkan scene per jenis shot");
    auto shots = classify_shots(*clips, *scenes, transcript ? &*transcript : nullptr, *brief);
    std::vector<std::string> ai_problems;

    std::vector<ClassifiedShot*> unclassified;
    for (auto& s : shots) {
        if (!s.category && !s.description.empty()) {
            unclassified.push_back(&s);
        }
    }
    if (use_ai_ && !unclassified.empty()) {
        auto provider = llm_(kShotClassifyTask);
        if (!provider) {
            ai_problems.push_back(provider.error().message);
        }
        for (std::size_t from = 0; provider && from < unclassified.size(); from += kClassifyBatch) {
            if (ctx.stop.stop_requested()) {
                return make_error(ErrorCode::Cancelled, "Evaluasi footage dibatalkan.");
            }
            ctx.report(name(), kClassifyShare * static_cast<double>(from) / static_cast<double>(unclassified.size()),
                       std::format("Menentukan jenis shot {}/{}", from + 1, unclassified.size()));
            std::string text;
            const std::size_t to = std::min(unclassified.size(), from + kClassifyBatch);
            for (std::size_t i = from; i < to; ++i) {
                const auto* s = unclassified[i];
                text += std::format("{} | {:.1f} dtk | {} | {}\n", s->scene_id, s->duration_s(), s->description,
                                    s->speech_share > 0.0 ? std::format("ucapan {:.0f}%", s->speech_share * kFull)
                                                          : std::string("tanpa ucapan"));
            }
            auto request =
                build_llm_request(kShotClassifyTask, "shot_classify", {{"theme", tpl->name}, {"scenes", text}});
            if (!request) {
                return tl::unexpected(request.error());
            }
            auto answer = request_json(**provider, *request, ctx.stop);
            if (!answer) {
                if (answer.error().code == ErrorCode::Cancelled) {
                    return tl::unexpected(answer.error());
                }
                ai_problems.push_back(answer.error().message);
                break;
            }
            for (const auto& a : answer->value.at("items")) {
                const auto id = a.at("scene_id").get<std::string>();
                for (std::size_t i = from; i < to; ++i) {
                    if (unclassified[i]->scene_id == id) {
                        unclassified[i]->category = a.at("category").get<models::ShotCategory>();
                    }
                }
            }
        }
    }

    std::unique_ptr<ILlmProvider> matcher;
    MatchChooser chooser;
    if (use_ai_) {
        if (auto provider = llm_(kShotMatchTask)) {
            matcher = std::move(*provider);
            chooser = [&](const models::ShotItem& item,
                          const std::vector<const ClassifiedShot*>& candidates) -> Result<MatchChoice> {
                ctx.report(name(), kMatchShare, "Mencocokkan: " + item.description);
                std::string text;
                for (const auto* c : candidates) {
                    text += std::format("{} | {:.1f} dtk | {}\n", c->scene_id, c->duration_s(),
                                        c->description.empty() ? "(tanpa deskripsi)" : c->description);
                }
                auto request = build_llm_request(kShotMatchTask, "shot_match",
                                                 {{"description", item.description},
                                                  {"category", category_label(item.category)},
                                                  {"day", std::to_string(item.day)},
                                                  {"candidates", text}});
                if (!request) {
                    return tl::unexpected(request.error());
                }
                auto answer = request_json(*matcher, *request, ctx.stop);
                if (!answer) {
                    return tl::unexpected(answer.error());
                }
                MatchChoice choice;
                choice.reason = answer->value.at("reason").get<std::string>();
                if (auto id = answer->value.at("scene_id").get<std::string>(); !id.empty()) {
                    choice.scene_id = id;
                }
                return choice;
            };
        } else {
            ai_problems.push_back(provider.error().message);
        }
    }
    ctx.report(name(), kClassifyShare, "Mencocokkan footage dengan shot list");
    auto matched = match_shots(*list, shots, chooser);
    if (!matched && matched.error().code != ErrorCode::Cancelled && chooser) {
        ai_problems.push_back(matched.error().message);
        matched = match_shots(*list, shots);
    }
    if (!matched) {
        return tl::unexpected(matched.error());
    }

    const auto now = now_iso8601_utc();
    auto report = build_gap_report(*list, *matched, shots, tpl->balance, *brief, now);

    if (use_ai_ && !shots.empty()) {
        ctx.report(name(), kMatchShare + (kFull - kMatchShare) / 2, "Menulis saran untuk besok");
        auto provider = llm_(kGapReportTask);
        if (!provider) {
            ai_problems.push_back(provider.error().message);
        } else {
            const auto described = [&](const std::vector<std::string>& ids, bool required_only) {
                std::vector<std::string> out;
                for (const auto& id : ids) {
                    const auto it =
                        std::ranges::find_if(list->items, [&](const models::ShotItem& i) { return i.id == id; });
                    if (it != list->items.end() && (!required_only || it->priority == models::ShotPriority::Required)) {
                        out.push_back(std::format("- {} (hari ke-{}, {})", it->description, it->day,
                                                  category_label(it->category)));
                    }
                }
                return lines(out);
            };
            std::vector<std::string> retake;
            for (const auto& r : report.retake) {
                const auto it =
                    std::ranges::find_if(list->items, [&](const models::ShotItem& i) { return i.id == r.item_id; });
                if (it != list->items.end()) {
                    retake.push_back(std::format("- {} ({}): {}", it->description, json_name(it->priority), r.reason));
                }
            }
            std::vector<std::string> tomorrow;
            if (report.next_day) {
                for (const auto& i : list->items) {
                    if (i.day == *report.next_day && i.priority == models::ShotPriority::Required) {
                        tomorrow.push_back("- " + i.description);
                    }
                }
            }
            std::vector<std::string> recorded;
            recorded.reserve(report.days_with_footage.size());
            for (const int d : report.days_with_footage) {
                recorded.push_back("hari ke-" + std::to_string(d));
            }
            std::map<std::string, std::string> values = {
                {"destination", brief->destination},
                {"days", std::to_string(brief->days)},
                {"recorded_days", join(recorded, ", ", "waktu rekam tidak diketahui")},
                {"next_day", report.next_day ? "hari ke-" + std::to_string(*report.next_day)
                                             : std::string("sisa trip atau trip berikutnya")},
                {"location_notes", brief->location_notes.empty() ? std::string("(tidak ada)") : brief->location_notes},
                {"summary", report.summary},
                {"retake", lines(retake)},
                {"missing", described(report.missing, true)},
                {"imbalance", lines(report.imbalance)},
                {"tomorrow", lines(tomorrow)},
                {"tips", lines(list->tech_tips)},
                {"feedback", ""}};
            std::string allowed = allowed_fact_text(*brief, *tpl);
            for (const auto& i : list->items) {
                allowed += i.description + "\n" + i.tips + "\n";
            }
            for (int attempt = 0; attempt <= kMaxShotRepairs; ++attempt) {
                auto request = build_llm_request(kGapReportTask, "gap_report", values);
                if (!request) {
                    return tl::unexpected(request.error());
                }
                auto answer = request_json(**provider, *request, ctx.stop);
                if (!answer) {
                    if (answer.error().code == ErrorCode::Cancelled) {
                        return tl::unexpected(answer.error());
                    }
                    ai_problems.push_back(answer.error().message);
                    break;
                }
                auto suggestions = answer->value.at("suggestions").get<std::vector<std::string>>();
                const auto ai_summary = answer->value.at("summary").get<std::string>();
                std::vector<std::string> facts;
                for (const auto& text : suggestions) {
                    for (auto& f : invented_facts(text, allowed)) {
                        facts.push_back(std::move(f));
                    }
                }
                for (auto& f : invented_facts(ai_summary, allowed)) {
                    facts.push_back(std::move(f));
                }
                if (facts.empty()) {
                    report.summary += " " + ai_summary;
                    report.suggestions = std::move(suggestions);
                    report.generated_by = answer->generated_by;
                    break;
                }
                ctx.log.info("Saran AI menyebut fakta yang tidak ada di catatan: {}", join(facts));
                if (attempt == kMaxShotRepairs) {
                    ai_problems.push_back("saran AI menyebut fakta lokasi yang tidak ada di catatan (" + join(facts) +
                                          ")");
                    break;
                }
                values["feedback"] =
                    "\nJawaban sebelumnya menyebut fakta yang tidak ada di catatan lokasi: " + join(facts) +
                    ". Tulis ulang tanpa harga, jam buka, atau jarak tersebut.";
            }
        }
    }
    for (const auto& p : ai_problems) {
        ctx.log.warn("Evaluasi footage tanpa sebagian bantuan AI: {}", p);
    }

    // Statuses go into the list as it is now: ticks made on a phone during the evaluation stay.
    auto updated = update_shot_list(ctx.paths, ctx.project, [&](models::ShotList& current) -> Result<void> {
        for (auto& item : current.items) {
            const auto it =
                std::ranges::find_if(list->items, [&](const models::ShotItem& i) { return i.id == item.id; });
            if (it != list->items.end()) {
                item.status = it->status;
                item.matched_clips = it->matched_clips;
                item.match_reason = it->match_reason;
            }
        }
        ++current.revision;
        current.updated_at = now;
        return {};
    });
    if (!updated) {
        return tl::unexpected(updated.error());
    }
    *list = std::move(*updated);
    report.shotlist_revision = list->revision;
    if (auto saved = save_document(file_of<models::GapReport>(ctx.paths, ctx.project), report); !saved) {
        return tl::unexpected(saved.error());
    }
    const auto md = gap_report_markdown(report, *list, *brief);
    if (auto saved = write_text_file_atomic(ctx.paths.project_file(ctx.project, kGapReportMd), md); !saved) {
        return tl::unexpected(saved.error());
    }
    ctx.report(name(), kFull,
               std::format("{} shot sudah ada, {} perlu diulang, {} belum ada", report.fulfilled.size(),
                           report.retake.size(), report.missing.size()));
    return {};
}

// ---------------------------------------------------------------- shot history

Result<void> record_shot_history(const Paths& paths, const std::string& project) {
    auto p = project_of(paths, project);
    if (!p) {
        return tl::unexpected(p.error());
    }
    auto plan = load_document<models::EditPlan>(paths.project_file(project, models::edit_plan_file(p->format)));
    auto scenes = load_document<models::SceneList>(file_of<models::SceneList>(paths, project));
    if (!plan || !scenes) {
        return {};  // nothing edited: nothing to learn from
    }
    models::ShotHistoryEntry entry;
    entry.project = project;
    entry.theme = p->theme;
    entry.recorded_at = now_iso8601_utc();
    entry.used_s = used_seconds(*plan, *scenes);
    if (auto list = load_document<models::ShotList>(file_of<models::ShotList>(paths, project))) {
        entry.subtypes = list->subtypes;
        for (const auto& i : list->items) {
            if (i.priority == models::ShotPriority::Required) {
                ++entry.required_total;
                entry.required_fulfilled += i.status == models::ShotStatus::Done ? 1 : 0;
            }
        }
    }
    models::ShotHistory history;
    if (auto loaded = load_document<models::ShotHistory>(paths.shot_history_file())) {
        history = std::move(*loaded);
    } else if (loaded.error().code != ErrorCode::NotFound) {
        return tl::unexpected(loaded.error());
    }
    std::erase_if(history.videos, [&](const models::ShotHistoryEntry& e) { return e.project == project; });
    history.videos.push_back(std::move(entry));
    return save_document(paths.shot_history_file(), history);
}

}  // namespace tc
