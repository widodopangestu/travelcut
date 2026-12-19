#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// Every project under work/, sorted by creation time (newest first). Unreadable project.json
// files are skipped.
std::vector<models::Project> list_projects(const Paths& paths);

// Parses an Indonesian status name (rencana ... tayang).
Result<models::ProjectStatus> parse_project_status(std::string_view text);

// Changes the status. siap_upload and terjadwal need a current quality report of the final
// render without red findings; terjadwal also needs an upload date (given here or set before).
// tayang sets the upload date to today when it is empty.
Result<models::Project> change_project_status(const Paths& paths, const std::string& project,
                                              models::ProjectStatus status,
                                              const std::optional<std::string>& upload_date = std::nullopt);

// Changes the plan of a project from a JSON object with any of: name, trip_start, trip_end,
// upload_date (null clears a date) and trip_type. Dates are checked (trip_end not before
// trip_start); other keys are refused.
Result<models::Project> change_project_plan(const Paths& paths, const std::string& project,
                                            const nlohmann::json& changes);

struct TrashEntry {
    std::string entry;    // folder name inside <DATA>/trash
    std::string project;  // original id
    std::string deleted_at;
};

// Moves work/<project>/ to <DATA>/trash/ (footage folders are never touched). Refused while a
// TravelCut program is working on the project.
Result<TrashEntry> trash_project(const Paths& paths, const std::string& project);
std::vector<TrashEntry> list_trash(const Paths& paths);
// Moves a trashed project back to work/; refused when a project with that id exists again.
Result<models::Project> restore_project(const Paths& paths, const std::string& entry);

}  // namespace tc
