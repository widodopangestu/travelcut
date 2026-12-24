#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "core/Models.hpp"
#include "core/ShotSync.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/IStage.hpp"

namespace tc {

constexpr std::string_view kShotPlanTask = "shot_plan";
constexpr std::string_view kGapReportTask = "gap_report";
constexpr std::string_view kShotClassifyTask = "shot_classify";
constexpr std::string_view kShotMatchTask = "shot_match";
constexpr int kMaxShotRepairs = 3;          // after the first answer, at most 3 rounds of feedback
constexpr std::size_t kClassifyBatch = 20;  // scenes per shot_classify request
constexpr std::string_view kGapReportMd = "gap_report.md";
constexpr std::string_view kPreviousShotList = "shotlist.prev.json";

// work/<project>/brief.json. A missing brief explains how to make one.
Result<models::Brief> load_brief(const Paths& paths, const std::string& project);
// Checks and saves the brief (dates, days, members; sub-types must exist in the theme's template).
Result<models::Brief> save_brief(const Paths& paths, const std::string& project, models::Brief brief);
std::string brief_hash(const models::Brief& brief);

Result<models::ShotList> load_shot_list(const Paths& paths, const std::string& project);

// Every change to shotlist.json (GUI edits, ticks from phones, the evaluation's statuses) is a
// load -> change -> save under work/<project>/shotlist.lock, so a tick that arrives while the
// footage is evaluated is never lost. The lock is held only for that moment (not for a whole run,
// unlike the project lock), so ticking keeps working while a video renders.
Result<models::ShotList> update_shot_list(const Paths& paths, const std::string& project,
                                          const std::function<Result<void>(models::ShotList&)>& change);

// Changes made on the phone (Di Lokasi mode), possibly offline: see sync_shot_changes.
struct OfflineSync {
    models::ShotList list;
    SyncResult result;
};
Result<OfflineSync> sync_offline_changes(const Paths& paths, const std::string& project,
                                         const std::vector<ShotChange>& changes);

// Saves a shot list edited by the user (GUI): `expected_revision` must be the saved one
// (Conflict otherwise: another device changed it), the list is validated against the brief and
// the template, the revision goes up by one.
Result<models::ShotList> save_edited_shot_list(const Paths& paths, const std::string& project, models::ShotList list,
                                               int expected_revision);

// ShotPlanner. Builds the list from the theme's template and the brief; with AI, the shot_plan
// LLM adapts it (validated, at most kMaxShotRepairs rounds of feedback). If the AI cannot make a
// valid list, the template list is saved with a warning that says why. Ticks on items that keep
// their id survive; the previous list is kept as shotlist.prev.json.
class ShotPlanStage final : public IStage {
public:
    ShotPlanStage(LlmProviderFactory llm, bool use_ai) : llm_(std::move(llm)), use_ai_(use_ai) {}

    [[nodiscard]] std::string_view name() const override { return "shotlist"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    LlmProviderFactory llm_;
    bool use_ai_;
};

// Footage evaluation (Evaluasi footage) after analyze: classifies scenes (shot_classify for those
// without a category), matches them to the shot list (shot_match chooses between candidates),
// and writes gap_report.json/.md with suggestions for the next day (gap_report). Without AI, or
// when the LLM fails, the rule-based results are kept and the log says why.
class GapStage final : public IStage {
public:
    GapStage(LlmProviderFactory llm, bool use_ai) : llm_(std::move(llm)), use_ai_(use_ai) {}

    [[nodiscard]] std::string_view name() const override { return "evaluasi"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    LlmProviderFactory llm_;
    bool use_ai_;
};

// Records the shot categories used by the final edit in <DATA>/data/shot_history.json (one
// entry per project, replaced when recorded again). Called when a project is published.
Result<void> record_shot_history(const Paths& paths, const std::string& project);

}  // namespace tc
