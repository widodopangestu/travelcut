#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/ShotTemplate.hpp"

namespace tc {

constexpr double kDefaultUtcOffsetH = 7.0;  // WIB, when the brief names no time zone

// A scene as the footage evaluation sees it (ShotClassifier).
struct ClassifiedShot {
    std::string scene_id;
    std::string clip_id;
    std::string clip_name;  // file name of the original clip, for the report
    double start_s{0.0};
    double end_s{0.0};
    std::optional<int> day;  // trip day from the recording time; unknown time = any day
    std::optional<models::ShotCategory> category;
    models::Orientation orientation{models::Orientation::Landscape};
    std::string description;
    double speech_share{0.0};  // part of the scene with speech
    double score{0.0};         // beauty + family + moment, 0..30
    std::vector<models::QualityIssue> issues;

    [[nodiscard]] double duration_s() const { return end_s - start_s; }
    // Major quality problems make a scene unusable for a shot ("goyang berat, terlalu gelap berat").
    [[nodiscard]] std::string major_problems() const;
    [[nodiscard]] bool usable() const { return major_problems().empty(); }
};

// Trip day (1-based) of a UTC timestamp, with the trip's offset from UTC in hours. Recordings
// before the trip count as day 1 (preparation), after it as the last day (going home).
std::optional<int> trip_day(const std::optional<std::string>& recorded_at_utc, const models::Brief& brief);

// One classified shot per scene. The category comes from the vision model (analyze); a scene
// without one but with speech for most of it is "bicara_ke_kamera"; other scenes stay without a
// category, for `classify_missing` (LLM, task shot_classify) to fill in.
std::vector<ClassifiedShot> classify_shots(const models::ClipList& clips, const models::SceneList& scenes,
                                           const models::Transcript* transcript, const models::Brief& brief);

// Asks for the category of scenes that have a description but no category. Returns scene id ->
// category for the scenes it could classify.
using CategoryClassifier = std::function<Result<std::map<std::string, models::ShotCategory>>(
    const std::vector<const ClassifiedShot*>& unclassified)>;

// Picks which candidate scene really shows an item (task shot_match). nullopt = none of them;
// the reason explains why, in Indonesian.
struct MatchChoice {
    std::optional<std::string> scene_id;
    std::string reason;
};
using MatchChooser = std::function<Result<MatchChoice>(const models::ShotItem& item,
                                                       const std::vector<const ClassifiedShot*>& candidates)>;

constexpr std::size_t kMaxMatchCandidates = 8;

struct MatchSummary {
    std::vector<int> days_with_footage;  // known trip days that have scenes, sorted
    int used_choices{0};                 // items decided by the chooser
};

// ShotMatcher: sets status, matched_clips and match_reason of every item. Required items first,
// then by day; a scene fulfils at most one item. A candidate has the same category (drone counts
// as establishing) and the same day (when both are known). The best usable candidate that is long
// enough and has the right orientation fulfils the item ("sudah"); only unusable, short or
// wrongly oriented candidates mean "perlu_ulang"; no candidate leaves it "belum".
// `choose` (optional) decides between several good candidates by their descriptions.
Result<MatchSummary> match_shots(models::ShotList& list, const std::vector<ClassifiedShot>& shots,
                                 const MatchChooser& choose = {});

// ShotStats: usable scenes per category (count and seconds).
std::map<std::string, models::CategoryStat> shot_stats(const std::vector<ClassifiedShot>& shots);

// Imbalance against the template: categories below their minimum share of usable seconds, and
// recorded days without a category the template wants every day.
std::vector<std::string> shot_imbalance(const std::vector<ClassifiedShot>& shots, const ShotBalance& balance,
                                        const std::vector<int>& days_with_footage);

// GapReport without the LLM: fulfilled / retake / missing / upcoming / ticked-but-not-found,
// a summary line and rule-based suggestions for the next day.
models::GapReport build_gap_report(const models::ShotList& list, const MatchSummary& match,
                                   const std::vector<ClassifiedShot>& shots, const ShotBalance& balance,
                                   const models::Brief& brief, const std::string& created_at);

// The report as Markdown (gap_report.md), item ids replaced by their descriptions.
std::string gap_report_markdown(const models::GapReport& report, const models::ShotList& list,
                                const models::Brief& brief);

// The shot list as a printable Markdown checklist, per day.
std::string shot_list_markdown(const models::ShotList& list, const models::Brief& brief);

// Seconds per shot category used by an edit plan (segments overlapping categorised scenes).
std::map<std::string, double> used_seconds(const models::EditPlan& plan, const models::SceneList& scenes);

// Short text about what earlier videos of this theme used, for the shot_plan prompt.
std::string history_summary(const models::ShotHistory& history, models::Theme theme, std::size_t last = 5);

// Indonesian label of a shot category / quality issue ("bicara ke kamera", "goyang").
std::string category_label(models::ShotCategory category);
std::string issue_label(models::IssueType type);

}  // namespace tc
