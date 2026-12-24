#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

struct NewProjectOptions {
    std::string id;
    std::optional<std::string> name;
    std::vector<std::filesystem::path> input_dirs;
    std::string format{"panduan_keluarga"};
    models::Theme theme{models::Theme::Other};
    models::TripType trip_type{models::TripType::FullShoot};
    std::vector<std::string> extra_formats;
};

// Creates work/<id>/project.json. Input folders must exist and must not contain <DATA>
// (TravelCut never writes inside footage folders).
Result<models::Project> create_project(const Paths& paths, const NewProjectOptions& options);

// Loads work/<id>/project.json with an actionable message when the project does not exist.
Result<models::Project> load_project(const Paths& paths, const std::string& id);
Result<void> save_project(const Paths& paths, const models::Project& project);

// True when `inner` is `outer` or lies inside it (after resolving "..", symlinks where possible).
bool path_is_within(const std::filesystem::path& inner, const std::filesystem::path& outer);

}  // namespace tc
