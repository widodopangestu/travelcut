#pragma once

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Format.hpp"
#include "core/Models.hpp"
#include "core/StoryInput.hpp"

namespace tc {

// The moments chosen for one Short, per section of the Shorts format.
struct ShortPick {
    std::string title;  // suggestion for the upload, may be empty
    std::string music_mood;
    std::map<std::string, std::vector<std::string>> sections;  // section id -> moment ids
};

constexpr std::size_t kMaxShortMoments = 60;  // moments offered to the LLM

// Rule-based picks for `count` Shorts: each starts with a strong moment (a different clip
// where possible), continues with nearby moments in time order and ends on a calm shot. Moments
// are not reused across Shorts until the footage runs out.
std::vector<ShortPick> pick_shorts(const std::vector<Moment>& moments, const VideoFormat& format, double target_s,
                                   int count, models::Theme theme);

// Problems in picks from the LLM (unknown moments, missing required sections, a moment twice in
// one Short, a wrong number of Shorts, a mood not in the format, prices or distances in a
// title). Indonesian, for the repair feedback.
std::vector<std::string> check_short_picks(const std::vector<ShortPick>& picks, const std::vector<Moment>& moments,
                                           const VideoFormat& format, int count);

// Picks from a shorts_plan answer (already schema-checked).
std::vector<ShortPick> picks_from_answer(const nlohmann::json& answer);

// The edit plan of one Short: a piece of every picked moment, sized to the section targets
// (speech starts at its beginning, other moments are cut around their middle). Run tidy_plan
// and validate_plan on the result.
models::EditPlan build_short_plan(const ShortPick& pick, const std::vector<Moment>& moments, const VideoFormat& format,
                                  const std::string& output, double target_s);

// "m3 | 6 dtk | reaksi | 7/9/8 | anak berlari ke ombak | ucapan" lines, shorter than
// moments_text because the CPU model reads every token.
std::string short_moments_text(const std::vector<Moment>& moments);

}  // namespace tc
