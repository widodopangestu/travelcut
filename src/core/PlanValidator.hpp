#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/Format.hpp"
#include "core/Models.hpp"

namespace tc {

struct TimeRange {
    double start_s{0.0};
    double end_s{0.0};
};

struct LabeledRange {
    double start_s{0.0};
    double end_s{0.0};
    std::string label;
};

// Everything the validator needs besides the plan itself.
struct PlanContext {
    const VideoFormat* format{nullptr};
    double target_s{0.0};                                       // effective target duration
    std::map<std::string, models::Clip> clips;                  // by clip id
    std::map<std::string, std::vector<TimeRange>> speech;       // spoken sentences per clip
    std::map<std::string, std::vector<LabeledRange>> problems;  // major quality issues per clip
    std::vector<std::string> places;                            // allowed location texts (glossary)
    std::map<std::string, double> narrations;                   // recorded voiceovers: take id -> seconds
};

constexpr double kTotalTolerance = 0.15;    // total duration ±15% of the target
constexpr double kSectionTolerance = 0.20;  // each section ±20% of its share
constexpr double kCutTolerance = 0.15;      // a cut this close to a sentence edge is fine

PlanContext make_plan_context(const VideoFormat& format, double target_s, const models::ClipList& clips,
                              const models::Transcript* transcript, const models::SceneList* scenes,
                              std::vector<std::string> places);

enum class IssueLevel { Error, Warning };

struct PlanIssue {
    IssueLevel level{IssueLevel::Error};
    std::string section_id;  // empty = whole plan
    int segment{-1};         // 0-based, -1 = whole section
    std::string message;     // Indonesian, names the place and what to change
};

double segment_duration(const models::Segment& s);
double section_duration(const models::PlanSection& s);
double plan_duration(const models::EditPlan& plan);

// Target seconds per section present in the plan: shares of the present sections scaled to
// target_s; the last section gets at least the end screen time.
std::map<std::string, double> section_targets(const PlanContext& ctx, const models::EditPlan& plan);

// Checks every rule of the plan stage (see "Pipeline 8 tahap" in docs/DESIGN.md).
std::vector<PlanIssue> validate_plan(const models::EditPlan& plan, const PlanContext& ctx);
bool has_errors(const std::vector<PlanIssue>& issues);
// One line per issue, errors first.
std::string describe_issues(const std::vector<PlanIssue>& issues, std::size_t limit = 20);

// Mechanical fixes that need no LLM: clamp to the clip, move cuts out of sentences, then
// shorten or lengthen segments (ends only, within the clip, never across another segment of
// the same clip and never inside a sentence) so every section gets near its target. Narration
// segments are left as they are: their length is the recording's.
void tidy_plan(models::EditPlan& plan, const PlanContext& ctx);

// The cut point nearest to `t` that is not inside a sentence of `clip_id` (searching in the
// given direction: -1 earlier, +1 later, 0 nearest).
double cut_point(const PlanContext& ctx, const std::string& clip_id, double t, int direction);

}  // namespace tc
