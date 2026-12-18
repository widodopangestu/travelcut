#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// Data for "Menjaga kualitas hasil AI" (Fase 15; the API exists since Fase 7A).

// Names of the prompts in prompts/*.md, e.g. "youtube_metadata".
std::vector<std::string> prompt_names();

// Appends to work/<project>/feedback.json; id and created_at are filled in.
Result<models::FeedbackEntry> add_feedback(const Paths& paths, const std::string& project, models::FeedbackEntry entry);
Result<models::FeedbackList> load_feedback(const Paths& paths, const std::string& project);

// data/fewshot/<prompt>.json: at most models::kMaxFewShot examples per prompt.
Result<models::FewShotSet> load_fewshot(const Paths& paths, const std::string& prompt);
Result<models::FewShotExample> add_fewshot(const Paths& paths, const std::string& prompt,
                                           models::FewShotExample example);
Result<void> remove_fewshot(const Paths& paths, const std::string& prompt, const std::string& id);

// data/eval_history.json (empty until `travelcut eval` runs, Fase 15).
Result<models::EvalHistory> load_eval_history(const Paths& paths);

}  // namespace tc
