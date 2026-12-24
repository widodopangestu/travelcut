#pragma once

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Format.hpp"
#include "core/Models.hpp"
#include "core/PlanValidator.hpp"

namespace tc {

// A piece of footage the story LLM may pick, identified by a short id ("m12") so the model
// never has to copy long clip ids or invent timestamps outside the footage.
struct Moment {
    std::string id;
    std::string clip_id;
    double start_s{0.0};
    double end_s{0.0};
    std::string category;  // shot category or "sorotan" for a clip highlight
    std::optional<models::SceneScores> scores;
    std::string description;
    std::string speech;
    std::string problems;  // major quality issues, comma separated
};

constexpr std::size_t kMaxMoments = 150;
constexpr std::size_t kMaxMomentSpeech = 160;

// Scenes and clip highlights in clip order. When there are more than `max_count`, the best
// scored ones (speech counts extra) are kept.
std::vector<Moment> build_moments(const models::ClipList& clips, const models::SceneList* scenes,
                                  const models::Transcript* transcript, const models::ClipSummaryList* summaries,
                                  std::size_t max_count = kMaxMoments);

// Seconds of footage without major quality problems (all footage when nothing was analysed).
double usable_footage_s(const models::ClipList& clips, const models::SceneList* scenes);

// Spoken words of a clip between two times, at most max_chars characters.
std::string speech_between(const models::Transcript* transcript, const std::string& clip_id, double start_s,
                           double end_s, std::size_t max_chars);
// "[3.2–5.0] kalimat" lines for one clip.
std::string speech_lines(const models::Transcript* transcript, const std::string& clip_id);

std::string moments_text(const std::vector<Moment>& moments);
// "1. hook (wajib) ~30 dtk: Momen terbaik ..." lines; targets as in section_targets().
std::string sections_text(const VideoFormat& format, double target_s);
std::string summaries_text(const models::ClipSummaryList& summaries, const models::ClipList& clips);

struct PlanDraft {
    models::EditPlan plan;
    std::vector<PlanIssue> issues;  // answer problems found while converting (unknown moments)
};

// Turns a plan_story answer into an edit plan (segment ids "<section>-<n>").
PlanDraft plan_from_answer(const nlohmann::json& answer, const std::vector<Moment>& moments, const VideoFormat& format,
                           double target_s);

}  // namespace tc
