#include "core/ShortsPlanner.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

#include "core/PlanValidator.hpp"
#include "core/ShotListRules.hpp"

namespace tc {

namespace {

constexpr double kMomentWeight = 1.5;
constexpr double kHighlightBonus = 2.0;
constexpr double kUnscored = 5.0;
constexpr double kFillMargin = 1.1;  // pick a little more footage than the section needs
constexpr std::size_t kMaxBodyMoments = 8;
constexpr std::size_t kMaxTitle = 60;
constexpr std::size_t kTextChars = 70;

double length(const Moment& m) {
    return m.end_s - m.start_s;
}

double interest(const Moment& m) {
    double score = m.scores ? m.scores->beauty + m.scores->family + kMomentWeight * m.scores->moment : kUnscored;
    if (m.category == "sorotan") {
        score += kHighlightBonus;
    }
    return score;
}

bool calm(const Moment& m) {
    static const std::set<std::string> kCalm = {"establishing", "penutup", "transisi", "timelapse", "drone"};
    return kCalm.contains(m.category);
}

std::string mood_for(const VideoFormat& format, models::Theme theme) {
    std::string preferred;
    if (theme == models::Theme::Beach) {
        preferred = "pantai_ceria";
    } else if (theme == models::Theme::Mountain) {
        preferred = "petualangan_hutan";
    }
    if (!preferred.empty() && std::ranges::find(format.music_moods, preferred) != format.music_moods.end()) {
        return preferred;
    }
    return format.music_moods.empty() ? std::string() : format.music_moods.front();
}

std::string shorten(std::string text, std::size_t max) {
    if (text.size() <= max) {
        return text;
    }
    auto cut = text.rfind(' ', max);
    text.resize(cut == std::string::npos ? max : cut);
    return text + "…";
}

// Seconds each section should get, like section_targets() for a plan that fills every section.
std::map<std::string, double> targets_for(const VideoFormat& format, double target_s) {
    models::EditPlan all;
    for (const auto& s : format.sections) {
        models::PlanSection section;
        section.id = s.id;
        section.segments.emplace_back();
        all.sections.push_back(std::move(section));
    }
    PlanContext ctx;
    ctx.format = &format;
    ctx.target_s = target_s;
    return section_targets(ctx, all);
}

}  // namespace

std::vector<ShortPick> pick_shorts(const std::vector<Moment>& moments, const VideoFormat& format, double target_s,
                                   int count, models::Theme theme) {
    std::vector<ShortPick> picks;
    if (format.sections.empty() || moments.empty() || count <= 0) {
        return picks;
    }
    std::vector<std::size_t> usable;
    for (std::size_t i = 0; i < moments.size(); ++i) {
        if (moments[i].problems.empty() && length(moments[i]) >= format.min_segment_s) {
            usable.push_back(i);
        }
    }
    if (usable.empty()) {  // only problematic footage: better something than nothing
        for (std::size_t i = 0; i < moments.size(); ++i) {
            usable.push_back(i);
        }
    }
    const auto targets = targets_for(format, target_s);
    const auto need_of = [&](const std::string& id) {
        return (targets.contains(id) ? targets.at(id) : 0.0) * kFillMargin;
    };
    const std::string& first = format.sections.front().id;
    const std::string& last = format.sections.back().id;
    std::set<std::size_t> used;  // across Shorts
    std::set<std::string> seed_clips;
    const auto by_interest = [&](std::size_t a, std::size_t b) { return interest(moments[a]) > interest(moments[b]); };

    for (int k = 0; k < count; ++k) {
        ShortPick pick;
        pick.music_mood = mood_for(format, theme);
        std::set<std::size_t> mine;
        // Seed: the most interesting moment not used yet, from a clip no other Short starts with.
        std::vector<std::size_t> ranked = usable;
        std::ranges::stable_sort(ranked, by_interest);
        std::optional<std::size_t> seed;
        for (const bool new_clip_only : {true, false}) {
            for (const auto i : ranked) {
                if (!used.contains(i) && (!new_clip_only || !seed_clips.contains(moments[i].clip_id))) {
                    seed = i;
                    break;
                }
            }
            if (seed) {
                break;
            }
        }
        if (!seed) {
            seed = ranked[static_cast<std::size_t>(k) % ranked.size()];  // footage ran out: reuse
        }
        seed_clips.insert(moments[*seed].clip_id);
        mine.insert(*seed);
        pick.sections[first].push_back(moments[*seed].id);
        pick.title = shorten(moments[*seed].description, kMaxTitle);

        // Ending: calm shots, the most beautiful first, preferring footage after the seed; as
        // many as the ending needs (phone clips are often shorter than the section).
        std::vector<std::size_t> ending;
        if (format.sections.size() > 1) {
            std::vector<std::size_t> endings = usable;
            std::ranges::stable_sort(endings, [&](std::size_t a, std::size_t b) {
                const auto key = [&](std::size_t i) {
                    const double beauty = moments[i].scores ? moments[i].scores->beauty : kUnscored;
                    return std::tuple(!calm(moments[i]), used.contains(i), i < *seed, -beauty);
                };
                return key(a) < key(b);
            });
            const double need = need_of(last);
            double have = 0.0;
            for (const auto i : endings) {
                if (have >= need || ending.size() >= kMaxBodyMoments) {
                    break;
                }
                if (!mine.contains(i)) {
                    ending.push_back(i);
                    have += length(moments[i]);
                }
            }
        }
        const auto in_ending = [&](std::size_t i) { return std::ranges::find(ending, i) != ending.end(); };

        // Middle sections: moments next to the seed in time, later ones first.
        std::vector<std::size_t> near = usable;
        std::ranges::stable_sort(near, [&](std::size_t a, std::size_t b) {
            const auto key = [&](std::size_t i) {
                const auto distance = i > *seed ? i - *seed : *seed - i;
                return std::tuple(used.contains(i), i < *seed, distance);
            };
            return key(a) < key(b);
        });
        std::size_t next = 0;
        const auto fill = [&](const std::string& id, double have, std::vector<std::size_t> chosen) {
            const double need = need_of(id);
            for (; next < near.size() && have < need && chosen.size() < kMaxBodyMoments; ++next) {
                const auto i = near[next];
                if (mine.contains(i) || in_ending(i)) {
                    continue;
                }
                chosen.push_back(i);
                mine.insert(i);
                have += length(moments[i]);
            }
            std::ranges::sort(chosen);  // time order
            pick.sections[id].clear();
            for (const auto i : chosen) {
                pick.sections[id].push_back(moments[i].id);
            }
        };
        // The hook: the seed, then the moments right after it if the seed is too short.
        fill(first, length(moments[*seed]), {*seed});
        for (std::size_t s = 1; s + 1 < format.sections.size(); ++s) {
            fill(format.sections[s].id, 0.0, {});
        }
        if (!ending.empty() && last != first) {
            std::ranges::sort(ending);
            for (const auto i : ending) {
                mine.insert(i);
                pick.sections[last].push_back(moments[i].id);
            }
        }
        used.insert(mine.begin(), mine.end());
        picks.push_back(std::move(pick));
    }
    return picks;
}

std::vector<std::string> check_short_picks(const std::vector<ShortPick>& picks, const std::vector<Moment>& moments,
                                           const VideoFormat& format, int count) {
    std::vector<std::string> out;
    if (std::cmp_not_equal(picks.size(), count)) {
        out.push_back(std::format("Harus ada tepat {} Shorts, sekarang {}.", count, picks.size()));
    }
    std::set<std::string> known;
    for (const auto& m : moments) {
        known.insert(m.id);
    }
    for (std::size_t k = 0; k < picks.size(); ++k) {
        const auto& p = picks[k];
        const std::string label = std::format("Short {}", k + 1);
        std::set<std::string> seen;
        for (const auto& [section, ids] : p.sections) {
            if (format.section(section) == nullptr) {
                out.push_back(std::format("{}: bagian \"{}\" tidak ada di format.", label, section));
            }
            for (const auto& id : ids) {
                if (!known.contains(id)) {
                    out.push_back(std::format("{}: momen {} tidak ada di daftar.", label, id));
                } else if (!seen.insert(id).second) {
                    out.push_back(std::format("{}: momen {} dipakai lebih dari sekali.", label, id));
                }
            }
        }
        for (const auto& s : format.sections) {
            const auto it = p.sections.find(s.id);
            if (!s.optional && (it == p.sections.end() || it->second.empty())) {
                out.push_back(std::format("{}: bagian wajib \"{}\" kosong.", label, s.id));
            }
        }
        if (!p.music_mood.empty() && std::ranges::find(format.music_moods, p.music_mood) == format.music_moods.end()) {
            out.push_back(std::format("{}: mood musik \"{}\" tidak dikenal.", label, p.music_mood));
        }
        for (const auto& fact : invented_facts(p.title, "")) {
            out.push_back(std::format("{}: judul memuat \"{}\"; jangan menulis harga, jam, atau jarak.", label, fact));
        }
    }
    return out;
}

std::vector<ShortPick> picks_from_answer(const nlohmann::json& answer) {
    std::vector<ShortPick> picks;
    for (const auto& s : answer.at("shorts")) {
        ShortPick p;
        p.title = s.value("title", std::string());
        p.music_mood = s.value("music_mood", std::string());
        for (const auto& [section, ids] : s.at("sections").items()) {
            p.sections[section] = ids.get<std::vector<std::string>>();
        }
        picks.push_back(std::move(p));
    }
    return picks;
}

models::EditPlan build_short_plan(const ShortPick& pick, const std::vector<Moment>& moments, const VideoFormat& format,
                                  const std::string& output, double target_s) {
    models::EditPlan plan;
    plan.format = output;
    plan.target_duration_s = target_s;
    plan.end_screen_s = format.end_screen_s;
    if (!pick.title.empty()) {
        plan.title = pick.title;
    }
    const auto targets = targets_for(format, target_s);
    for (const auto& fs : format.sections) {
        const auto it = pick.sections.find(fs.id);
        if (it == pick.sections.end() || it->second.empty()) {
            continue;
        }
        std::vector<const Moment*> chosen;
        for (const auto& id : it->second) {
            const auto m = std::ranges::find_if(moments, [&](const Moment& x) { return x.id == id; });
            if (m != moments.end()) {
                chosen.push_back(&*m);
            }
        }
        if (chosen.empty()) {
            continue;
        }
        models::PlanSection section;
        section.id = fs.id;
        section.title = fs.title;
        section.music_mood = pick.music_mood;
        const double target = targets.contains(fs.id) ? targets.at(fs.id) : 0.0;
        // Equal pieces, limited by each moment's length; what a short moment cannot use goes to
        // the others.
        std::vector<double> pieces(chosen.size(), 0.0);
        double left = target;
        for (int round = 0; round < 3 && left > 0.01; ++round) {
            std::size_t open = 0;
            for (std::size_t i = 0; i < chosen.size(); ++i) {
                open += pieces[i] < length(*chosen[i]) ? 1 : 0;
            }
            if (open == 0) {
                break;
            }
            const double share = left / static_cast<double>(open);
            for (std::size_t i = 0; i < chosen.size(); ++i) {
                const double room = length(*chosen[i]) - pieces[i];
                const double add = std::min(room, share);
                if (room > 0.0) {
                    pieces[i] += add;
                    left -= add;
                }
            }
        }
        for (std::size_t i = 0; i < chosen.size(); ++i) {
            const auto& m = *chosen[i];
            const double piece = std::clamp(pieces[i], std::min(format.min_segment_s, length(m)), length(m));
            const double start = m.speech.empty() ? m.start_s + (length(m) - piece) / 2.0 : m.start_s;
            models::Segment seg;
            seg.id = std::format("{}-{}", fs.id, i + 1);
            seg.clip_id = m.clip_id;
            seg.start_s = start;
            seg.end_s = start + piece;
            seg.reason = shorten(m.description, kTextChars);
            section.segments.push_back(std::move(seg));
        }
        plan.sections.push_back(std::move(section));
    }
    return plan;
}

std::string short_moments_text(const std::vector<Moment>& moments) {
    std::string out;
    for (const auto& m : moments) {
        const std::string scores =
            m.scores ? std::format("{:.0f}/{:.0f}/{:.0f}", m.scores->beauty, m.scores->family, m.scores->moment) : "-";
        out += std::format("{} | {:.0f} dtk | {} | {} | {}", m.id, std::round(length(m)), m.category, scores,
                           shorten(m.description, kTextChars));
        if (!m.speech.empty()) {
            out += " | \"" + shorten(m.speech, kTextChars) + "\"";
        }
        if (!m.problems.empty()) {
            out += " | masalah: " + m.problems;
        }
        out += "\n";
    }
    return out;
}

}  // namespace tc
