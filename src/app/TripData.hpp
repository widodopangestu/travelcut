#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// work/<project>/costs.json: schema plus check_costs, updated_at stamped. Validation errors list
// every problem in `detail`.
Result<models::Costs> save_costs(const Paths& paths, const std::string& project, nlohmann::json document);
Result<models::Costs> load_costs(const Paths& paths, const std::string& project);  // empty when none yet

// work/<project>/kids_rating.json, the same way.
Result<models::KidsRating> save_kids_rating(const Paths& paths, const std::string& project, nlohmann::json document);
Result<models::KidsRating> load_kids_rating(const Paths& paths, const std::string& project);

// <DATA>/data/locations.json: unique ids, latitude and longitude together; the time a place
// changed is stamped. Empty library when the file does not exist yet.
Result<models::LocationLibrary> load_locations(const Paths& paths);
Result<models::LocationLibrary> save_locations(const Paths& paths, nlohmann::json document);

// The project's main format and extra formats (e.g. "shorts"). Every format must load; an extra
// equal to the main format or listed twice is refused.
Result<models::Project> change_project_formats(const Paths& paths, const std::string& project, const std::string& main,
                                               const std::vector<std::string>& extras);

}  // namespace tc
