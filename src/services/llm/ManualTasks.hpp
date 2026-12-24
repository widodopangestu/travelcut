#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Paths.hpp"

namespace tc {

// Paste mode for Claude tasks (Fase 12; the API exists since Fase 7A). Files in
// work/<project>/manual/ (<task> is the task, plus "-<output>" when a task runs per output):
//   <task>.prompt.md     prompt package to copy into the Claude chat (written by ManualProvider)
//   <task>.schema.json   JSON schema the answer must match
//   <task>.request.json  which request the package belongs to (hash) and the names hidden in it
//   <task>.answer.json   latest validated answer (written here)
//   answers/<hash>.json  every validated answer, by request: a stage asked again with the same
//                        request (e.g. after a restart) gets the same answer
//   <task>.skipped       the user chose the local model instead
enum class ManualTaskState { Waiting, Answered, Skipped };

struct ManualTask {
    std::string task;
    ManualTaskState state{ManualTaskState::Waiting};
    std::string updated_at;
    std::string prompt;    // prompts/<prompt>.md the package was made from ("" for old packages)
    std::string problems;  // waiting for a repair: what was wrong with the previous answer, "- ..." lines
};

// What <task>.request.json holds.
struct ManualRequest {
    int schema_version{1};
    std::string task;  // routing task, e.g. "story_plan"
    std::string key;   // file name part: task or task-<output>
    std::string prompt;
    int prompt_version{0};
    std::string hash;
    std::string created_at;
    std::string problems{};  // LlmRequest::problems, names hidden
};
TC_DEFINE_JSON(ManualRequest, schema_version, task, key, prompt, prompt_version, hash, created_at, problems)

nlohmann::json to_json(const ManualTask& task);

// Task names are file names: lowercase letters, digits, "_" and "-".
Result<void> validate_task_name(std::string_view task);

// work/<project>/manual/
std::filesystem::path manual_dir(const Paths& paths, const std::string& project);

// What the terminal shows when the pipeline stops at `task`: why (first question, or the problems
// of the previous answer) and the steps to continue.
std::string waiting_instructions(const std::string& project, const ManualTask& task,
                                 const std::filesystem::path& package);

std::vector<ManualTask> list_manual_tasks(const Paths& paths, const std::string& project);
Result<std::string> manual_prompt(const Paths& paths, const std::string& project, const std::string& task);

// Finds the JSON in a pasted answer: a ```json fenced block, otherwise the first balanced
// {...} or [...] (strings and escapes respected). Text around it is ignored.
Result<nlohmann::json> extract_json(std::string_view text);

// Extracts, validates against <task>.schema.json and saves <task>.answer.json. The error lists
// what is wrong so the answer can be pasted again.
Result<nlohmann::json> save_manual_answer(const Paths& paths, const std::string& project, const std::string& task,
                                          std::string_view pasted);
Result<void> skip_manual_task(const Paths& paths, const std::string& project, const std::string& task);
// Undoes "skip": the next run asks Claude again.
Result<void> reopen_manual_task(const Paths& paths, const std::string& project, const std::string& task);

}  // namespace tc
