#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/Paths.hpp"

namespace tc {

// Paste mode for Claude tasks (Fase 12; the API exists since Fase 7A). Files in
// work/<project>/manual/:
//   <task>.prompt.md    prompt package to copy into the Claude chat (written by ManualProvider)
//   <task>.schema.json  JSON schema the answer must match
//   <task>.answer.json  validated answer (written here)
//   <task>.skipped      the user chose the local model instead
enum class ManualTaskState { Waiting, Answered, Skipped };

struct ManualTask {
    std::string task;
    ManualTaskState state{ManualTaskState::Waiting};
    std::string updated_at;
};

nlohmann::json to_json(const ManualTask& task);

// Task names are file names: lowercase letters, digits and "_".
Result<void> validate_task_name(std::string_view task);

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

}  // namespace tc
