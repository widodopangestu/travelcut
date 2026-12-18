#include "core/StoryInput.hpp"

#include <algorithm>
#include <format>
#include <set>

namespace tc {

namespace {

constexpr double kSpeechBonus = 5.0;

std::string seconds(double s) {
    return std::format("{:.1f}", s);
}

std::string category_name(const std::optional<models::ShotCategory>& c) {
    return c ? nlohmann::json(*c).get<std::string>() : std::string("-");
}

double score_of(const Moment& m) {
    double s = m.scores ? m.scores->beauty + m.scores->family + m.scores->moment : 0.0;
    if (!m.speech.empty()) {
        s += kSpeechBonus;
    }
    if (!m.problems.empty()) {
        s -= kSpeechBonus;
    }
    return s;
}

}  // namespace

std::string speech_between(const models::Transcript* transcript, const std::string& clip_id, double start_s,
                           double end_s, std::size_t max_chars) {
    if (transcript == nullptr) {
        return {};
    }
    std::string text;
    for (const auto& clip : transcript->clips) {
        if (clip.clip_id != clip_id) {
            continue;
        }
        for (const auto& segment : clip.segments) {
            for (const auto& word : segment.words) {
                const double mid = (word.start_s + word.end_s) / 2.0;
                if (mid < start_s || mid >= end_s) {
                    continue;
                }
                if (text.size() + word.text.size() + 1 > max_chars) {
                    return text;
                }
                text += (text.empty() ? "" : " ") + word.text;
            }
        }
    }
    std::ranges::replace(text, '"', '\'');
    return text;
}

std::string speech_lines(const models::Transcript* transcript, const std::string& clip_id) {
    std::string out;
    if (transcript != nullptr) {
        for (const auto& clip : transcript->clips) {
            if (clip.clip_id != clip_id) {
                continue;
            }
            for (const auto& s : clip.segments) {
                out += "[" + seconds(s.start_s) + "–" + seconds(s.end_s) + "] " + s.text + "\n";
            }
        }
    }
    return out.empty() ? "(tidak ada ucapan)\n" : out;
}

std::vector<Moment> build_moments(const models::ClipList& clips, const models::SceneList* scenes,
                                  const models::Transcript* transcript, const models::ClipSummaryList* summaries,
                                  std::size_t max_count) {
    std::vector<Moment> moments;
    for (const auto& clip : clips.clips) {
        std::vector<Moment> own;
        if (scenes != nullptr) {
            for (const auto& scene : scenes->scenes) {
                if (scene.clip_id != clip.id) {
                    continue;
                }
                Moment m;
                m.clip_id = clip.id;
                m.start_s = scene.start_s;
                m.end_s = scene.end_s;
                m.category = category_name(scene.category);
                m.scores = scene.scores;
                m.description = scene.description.empty() ? "(tanpa deskripsi)" : scene.description;
                for (const auto& issue : scene.issues) {
                    if (issue.severity == models::IssueSeverity::Major) {
                        m.problems += (m.problems.empty() ? "" : ", ") + nlohmann::json(issue.type).get<std::string>();
                    }
                }
                own.push_back(std::move(m));
            }
        }
        if (own.empty()) {  // not analysed: the whole clip is one moment
            Moment m;
            m.clip_id = clip.id;
            m.end_s = clip.duration_s;
            m.category = "-";
            m.description = "(tanpa deskripsi)";
            own.push_back(std::move(m));
        }
        if (summaries != nullptr) {
            for (const auto& s : summaries->clips) {
                if (s.clip_id != clip.id) {
                    continue;
                }
                for (const auto& h : s.highlights) {
                    if (h.end_s <= h.start_s || h.start_s >= clip.duration_s) {
                        continue;
                    }
                    Moment m;
                    m.clip_id = clip.id;
                    m.start_s = h.start_s;
                    m.end_s = std::min(h.end_s, clip.duration_s);
                    m.category = "sorotan";
                    m.description = h.why;
                    own.push_back(std::move(m));
                }
            }
        }
        for (auto& m : own) {
            m.speech = speech_between(transcript, clip.id, m.start_s, m.end_s, kMaxMomentSpeech);
        }
        std::ranges::stable_sort(own, [](const Moment& a, const Moment& b) { return a.start_s < b.start_s; });
        for (auto& m : own) {
            moments.push_back(std::move(m));
        }
    }
    if (moments.size() > max_count) {
        std::vector<std::size_t> order(moments.size());
        for (std::size_t i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        std::ranges::stable_sort(
            order, [&](std::size_t a, std::size_t b) { return score_of(moments[a]) > score_of(moments[b]); });
        const std::set<std::size_t> keep(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(max_count));
        std::vector<Moment> kept;
        for (std::size_t i = 0; i < moments.size(); ++i) {
            if (keep.contains(i)) {
                kept.push_back(std::move(moments[i]));
            }
        }
        moments = std::move(kept);
    }
    for (std::size_t i = 0; i < moments.size(); ++i) {
        moments[i].id = "m" + std::to_string(i + 1);
    }
    return moments;
}

double usable_footage_s(const models::ClipList& clips, const models::SceneList* scenes) {
    double total = 0.0;
    std::set<std::string> analysed;
    if (scenes != nullptr) {
        for (const auto& s : scenes->scenes) {
            analysed.insert(s.clip_id);
            const bool major =
                std::ranges::any_of(s.issues, [](const auto& i) { return i.severity == models::IssueSeverity::Major; });
            if (!major) {
                total += s.end_s - s.start_s;
            }
        }
    }
    for (const auto& c : clips.clips) {
        if (!analysed.contains(c.id)) {
            total += c.duration_s;
        }
    }
    return total;
}

std::string moments_text(const std::vector<Moment>& moments) {
    std::string out;
    for (const auto& m : moments) {
        std::string scores = "-";
        if (m.scores) {
            scores = std::format("{:.0f}/{:.0f}/{:.0f}", m.scores->beauty, m.scores->family, m.scores->moment);
        }
        out += std::format("{} | {} | {}–{} | {} | {} | {} | \"{}\" | {}\n", m.id, m.clip_id, seconds(m.start_s),
                           seconds(m.end_s), m.category, scores, m.description, m.speech,
                           m.problems.empty() ? "-" : m.problems);
    }
    return out;
}

std::string sections_text(const VideoFormat& format, double target_s) {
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
    const auto targets = section_targets(ctx, all);
    std::string out;
    int n = 1;
    for (const auto& s : format.sections) {
        out += std::format("{}. {} ({}) ~{:.0f} dtk: {} — {}\n", n++, s.id, s.optional ? "opsional" : "wajib",
                           targets.at(s.id), s.title, s.description);
    }
    return out;
}

std::string summaries_text(const models::ClipSummaryList& summaries, const models::ClipList& clips) {
    std::string out;
    for (const auto& clip : clips.clips) {
        const auto it = std::ranges::find_if(summaries.clips, [&](const auto& s) { return s.clip_id == clip.id; });
        if (it != summaries.clips.end()) {
            out += std::format("{} ({:.0f} dtk, cocok untuk {}): {}\n", clip.id, clip.duration_s, it->suggested_section,
                               it->summary);
        }
    }
    return out.empty() ? "(belum ada ringkasan)\n" : out;
}

PlanDraft plan_from_answer(const nlohmann::json& answer, const std::vector<Moment>& moments, const VideoFormat& format,
                           double target_s) {
    PlanDraft draft;
    draft.plan.format = format.id;
    draft.plan.target_duration_s = target_s;
    draft.plan.end_screen_s = format.end_screen_s;
    for (const auto& s : answer.at("sections")) {
        models::PlanSection section;
        section.id = s.at("id").get<std::string>();
        const auto* known = format.section(section.id);
        section.title = known != nullptr ? known->title : section.id;
        section.chapter_title = s.at("chapter_title").get<std::string>();
        section.music_mood = s.at("music_mood").get<std::string>();
        for (const auto& pick : s.at("moments")) {
            const auto moment_id = pick.at("moment").get<std::string>();
            const auto m = std::ranges::find_if(moments, [&](const Moment& x) { return x.id == moment_id; });
            if (m == moments.end()) {
                draft.issues.push_back(
                    {IssueLevel::Error, section.id, -1,
                     "Bagian \"" + section.id + "\": momen \"" + moment_id + "\" tidak ada di daftar momen."});
                continue;
            }
            models::Segment seg;
            seg.id = std::format("{}-{}", section.id, section.segments.size() + 1);
            seg.clip_id = m->clip_id;
            seg.start_s = pick.at("start_s").get<double>();
            seg.end_s = pick.at("end_s").get<double>();
            seg.reason = pick.at("reason").get<std::string>();
            if (pick.contains("location_text")) {
                seg.location_text = pick.at("location_text").get<std::string>();
            }
            section.segments.push_back(std::move(seg));
        }
        draft.plan.sections.push_back(std::move(section));
    }
    return draft;
}

}  // namespace tc
