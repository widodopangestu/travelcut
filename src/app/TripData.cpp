#include "app/TripData.hpp"

#include <algorithm>
#include <set>

#include "core/Cards.hpp"
#include "core/Document.hpp"
#include "core/Format.hpp"
#include "core/ProjectStore.hpp"
#include "core/Schema.hpp"
#include "core/TimeUtil.hpp"

namespace tc {

namespace {

template <class T>
Result<T> parse(nlohmann::json& document, std::string_view label) {
    if (document.is_object() && !document.contains("schema_version")) {
        document["schema_version"] = models::DocumentTraits<T>::version;
    }
    if (auto valid = SchemaRegistry::builtin().validate(models::DocumentTraits<T>::kind, document, label); !valid) {
        return tl::unexpected(valid.error());
    }
    return document.get<T>();
}

Result<void> refuse(const std::vector<std::string>& problems) {
    if (problems.empty()) {
        return {};
    }
    std::string detail;
    for (const auto& p : problems) {
        detail += "- " + p + "\n";
    }
    return make_error(ErrorCode::Validation, problems.front(), detail);
}

template <class T>
std::filesystem::path project_doc(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<T>::file_name);
}

template <class T>
Result<T> load_or_empty(const std::filesystem::path& file) {
    auto doc = load_document<T>(file);
    if (!doc && doc.error().code == ErrorCode::NotFound) {
        return T{};
    }
    return doc;
}

}  // namespace

Result<models::Costs> save_costs(const Paths& paths, const std::string& project, nlohmann::json document) {
    if (auto p = load_project(paths, project); !p) {
        return tl::unexpected(p.error());
    }
    auto costs = parse<models::Costs>(document, "biaya");
    if (!costs) {
        return tl::unexpected(costs.error());
    }
    if (auto ok = refuse(check_costs(*costs)); !ok) {
        return tl::unexpected(ok.error());
    }
    costs->updated_at = now_iso8601_utc();
    if (auto saved = save_document(project_doc<models::Costs>(paths, project), *costs); !saved) {
        return tl::unexpected(saved.error());
    }
    return costs;
}

Result<models::Costs> load_costs(const Paths& paths, const std::string& project) {
    if (auto p = load_project(paths, project); !p) {
        return tl::unexpected(p.error());
    }
    return load_or_empty<models::Costs>(project_doc<models::Costs>(paths, project));
}

Result<models::KidsRating> save_kids_rating(const Paths& paths, const std::string& project, nlohmann::json document) {
    if (auto p = load_project(paths, project); !p) {
        return tl::unexpected(p.error());
    }
    auto rating = parse<models::KidsRating>(document, "nilai anak");
    if (!rating) {
        return tl::unexpected(rating.error());
    }
    if (auto ok = refuse(check_kids_rating(*rating)); !ok) {
        return tl::unexpected(ok.error());
    }
    rating->updated_at = now_iso8601_utc();
    if (auto saved = save_document(project_doc<models::KidsRating>(paths, project), *rating); !saved) {
        return tl::unexpected(saved.error());
    }
    return rating;
}

Result<models::KidsRating> load_kids_rating(const Paths& paths, const std::string& project) {
    if (auto p = load_project(paths, project); !p) {
        return tl::unexpected(p.error());
    }
    return load_or_empty<models::KidsRating>(project_doc<models::KidsRating>(paths, project));
}

Result<models::LocationLibrary> load_locations(const Paths& paths) {
    return load_or_empty<models::LocationLibrary>(paths.locations_file());
}

Result<models::LocationLibrary> save_locations(const Paths& paths, nlohmann::json document) {
    auto library = parse<models::LocationLibrary>(document, "lokasi");
    if (!library) {
        return tl::unexpected(library.error());
    }
    std::vector<std::string> problems;
    std::set<std::string> ids;
    for (const auto& l : library->locations) {
        if (!ids.insert(l.id).second) {
            problems.push_back("Id lokasi \"" + l.id + "\" dipakai lebih dari sekali.");
        }
        if (l.latitude.has_value() != l.longitude.has_value()) {
            problems.push_back("Lokasi \"" + l.name + "\": isi lintang dan bujur bersamaan, atau kosongkan keduanya.");
        }
    }
    if (auto ok = refuse(problems); !ok) {
        return tl::unexpected(ok.error());
    }
    // Stamp the places that changed since the stored version.
    const auto before = load_locations(paths).value_or(models::LocationLibrary{});
    const auto now = now_iso8601_utc();
    for (auto& l : library->locations) {
        const auto old =
            std::ranges::find_if(before.locations, [&](const models::Location& o) { return o.id == l.id; });
        models::Location compare = l;
        if (old != before.locations.end()) {
            compare.updated_at = old->updated_at;
        }
        if (old == before.locations.end() || nlohmann::json(compare) != nlohmann::json(*old)) {
            l.updated_at = now;
        } else {
            l.updated_at = old->updated_at;
        }
    }
    if (auto saved = save_document(paths.locations_file(), *library); !saved) {
        return tl::unexpected(saved.error());
    }
    return library;
}

Result<models::Project> change_project_formats(const Paths& paths, const std::string& project, const std::string& main,
                                               const std::vector<std::string>& extras) {
    auto loaded = load_project(paths, project);
    if (!loaded) {
        return tl::unexpected(loaded.error());
    }
    std::set<std::string> seen{main};
    for (const auto& id : extras) {
        if (!seen.insert(id).second) {
            return make_error(ErrorCode::InvalidArgument, "Format \"" + id + "\" dipilih lebih dari sekali.");
        }
    }
    for (const auto& id : seen) {
        if (auto format = load_format(paths, id); !format) {
            return tl::unexpected(format.error());
        }
    }
    loaded->format = main;
    loaded->extra_formats = extras;
    if (auto saved = save_project(paths, *loaded); !saved) {
        return tl::unexpected(saved.error());
    }
    return loaded;
}

}  // namespace tc
