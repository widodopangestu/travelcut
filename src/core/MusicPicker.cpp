#include "core/MusicPicker.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <ranges>

namespace tc {

namespace {

constexpr double kRecentPenalty = 1000.0;
constexpr double kRepeatPenalty = 100.0;
constexpr double kLoopPenalty = 10.0;
constexpr double kOtherMoodPenalty = 10000.0;
constexpr double kOtherPartPenalty = 1.0;  // only decides between otherwise equal songs
constexpr double kSkipIntroS = 0.5;        // shorter leading silence is not worth skipping

bool has_mood(const models::MusicTrack& t, const std::string& mood) {
    return std::ranges::find(t.moods, mood) != t.moods.end();
}

}  // namespace

std::set<std::string> recently_used(const models::MusicHistory& history, const std::string& project, int count) {
    std::vector<std::string> projects;  // most recent first
    for (const auto& use : std::ranges::reverse_view(history.uses)) {
        if (use.project != project && std::ranges::find(projects, use.project) == projects.end()) {
            projects.push_back(use.project);
        }
    }
    if (projects.size() > static_cast<std::size_t>(count)) {
        projects.resize(static_cast<std::size_t>(count));
    }
    std::set<std::string> out;
    for (const auto& u : history.uses) {
        if (std::ranges::find(projects, u.project) != projects.end()) {
            out.insert(u.track_id);
        }
    }
    return out;
}

MusicChoice pick_music(const MusicRequest& request, const models::MusicLibrary& library,
                       const models::MusicHistory& history, const std::set<std::string>& available) {
    MusicChoice out;
    out.plan.format = request.format;
    const auto recent = recently_used(history, request.project);
    std::vector<const models::MusicTrack*> usable;
    for (const auto& t : library.tracks) {
        if (available.contains(t.id)) {
            usable.push_back(&t);
        }
    }
    if (usable.empty()) {
        out.warnings.emplace_back(
            library.tracks.empty()
                ? "Belum ada lagu di Bank Musik; video dirender tanpa musik. Tambahkan lagu lewat music/inbox/."
                : "Belum ada lagu yang bisa dipakai (file ada di music/library/ dan lisensinya "
                  "lengkap); video dirender tanpa musik. Lengkapi di halaman Bank Musik.");
        return out;
    }

    std::set<std::string> used_here;
    std::set<std::string> missing_moods;
    std::string previous_mood;
    for (std::size_t i = 0; i < request.sections.size(); ++i) {
        const auto& [section_id, mood] = request.sections[i];
        const double length = i < request.durations.size() ? request.durations[i] : 0.0;
        models::MusicCue cue;
        cue.section_id = section_id;
        cue.volume_db = kDefaultMusicDb;
        cue.ducking_db = kDefaultDuckingDb;

        // Same mood as the section before: let that song keep playing.
        if (!out.plan.cues.empty() && mood == previous_mood && !mood.empty()) {
            const auto& prev = out.plan.cues.back();
            const auto* track = *std::ranges::find_if(usable, [&](const auto* t) { return t->id == prev.track_id; });
            const double prev_length = i > 0 && i - 1 < request.durations.size() ? request.durations[i - 1] : 0.0;
            const double offset = prev.start_offset_s + prev_length;
            if (track->duration_s <= 0.0 || offset + length <= track->duration_s) {
                cue.track_id = prev.track_id;
                cue.start_offset_s = offset;
                out.plan.cues.push_back(cue);
                continue;
            }
        }
        previous_mood = mood;

        const models::MusicTrack* best = nullptr;
        double best_cost = std::numeric_limits<double>::max();
        for (const auto* t : usable) {
            double cost = 0.0;
            if (!has_mood(*t, mood)) {
                cost += kOtherMoodPenalty;
            }
            if (recent.contains(t->id)) {
                cost += kRecentPenalty;
            }
            if (used_here.contains(t->id)) {
                cost += kRepeatPenalty;
            }
            if (t->duration_s > 0.0 && t->duration_s < length) {
                cost += kLoopPenalty;
            }
            if (i < request.story_parts.size() && !request.story_parts[i].empty() && !t->story_parts.empty() &&
                std::ranges::find(t->story_parts, request.story_parts[i]) == t->story_parts.end()) {
                cost += kOtherPartPenalty;
            }
            if (cost < best_cost) {  // ties: first in the library
                best = t;
                best_cost = cost;
            }
        }
        if (best == nullptr) {  // not reachable: `usable` is not empty
            continue;
        }
        if (!has_mood(*best, mood)) {
            missing_moods.insert(mood);
        }
        cue.track_id = best->id;
        if (best->analysis && best->analysis->start_s >= kSkipIntroS) {
            cue.start_offset_s = best->analysis->start_s;  // skip the silence before the song starts
        }
        used_here.insert(best->id);
        out.plan.cues.push_back(cue);
    }
    for (const auto& mood : missing_moods) {
        out.warnings.push_back(
            std::format("Tidak ada lagu dengan mood \"{}\"; dipakai lagu dengan mood lain. Tambahkan lagu bermood "
                        "itu lewat Bank Musik (lihat \"Saran lagu yang perlu dicari\").",
                        mood));
    }
    for (const auto& id : used_here) {
        if (recent.contains(id)) {
            out.warnings.push_back(
                std::format("Lagu \"{}\" juga dipakai di proyek yang baru-baru ini; stok lagu kurang.", id));
        }
    }
    return out;
}

void record_use(models::MusicHistory& history, const models::MusicPlan& plan, const std::string& project,
                const std::string& used_at) {
    std::erase_if(history.uses,
                  [&](const models::MusicUse& u) { return u.project == project && u.format == plan.format; });
    std::set<std::string> seen;
    for (const auto& cue : plan.cues) {
        if (seen.insert(cue.track_id).second) {
            history.uses.push_back({project, plan.format, cue.track_id, used_at});
        }
    }
}

}  // namespace tc
