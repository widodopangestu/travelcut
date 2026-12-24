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
// render without red findings. tayang sets the upload date.
Result<models::Project> change_project_status(const Paths& paths, const std::string& project,
                                              models::ProjectStatus status);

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
