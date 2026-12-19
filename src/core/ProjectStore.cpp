#include "core/ProjectStore.hpp"

#include <system_error>

#include "core/Document.hpp"
#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

bool path_is_within(const fs::path& inner, const fs::path& outer) {
    std::error_code ec;
    const auto a = fs::weakly_canonical(fs::absolute(inner), ec).lexically_normal();
    const auto b = fs::weakly_canonical(fs::absolute(outer), ec).lexically_normal();
    auto ai = a.begin();
    for (const auto& part : b) {
        if (part.empty()) {
            continue;  // trailing separator
        }
        if (ai == a.end() || *ai != part) {
            return false;
        }
        ++ai;
    }
    return true;
}

Result<models::Project> create_project(const Paths& paths, const NewProjectOptions& options) {
    if (auto valid = validate_project_id(options.id); !valid) {
        return tl::unexpected(valid.error());
    }
    std::error_code ec;
    const auto file = paths.project_file(options.id, models::DocumentTraits<models::Project>::file_name);
    if (fs::exists(file, ec)) {
        return make_error(ErrorCode::InvalidArgument,
                          "Proyek \"" + options.id +
                              "\" sudah ada. Pilih nama lain atau lanjutkan dengan travelcut run " + options.id + ".");
    }
    if (options.input_dirs.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Sebutkan folder footage dengan --input <folder>.");
    }
    models::Project project;
    project.id = options.id;
    project.name = options.name.value_or(options.id);
    project.format = options.format;
    project.extra_formats = options.extra_formats;
    project.theme = options.theme;
    project.trip_type = options.trip_type;
    project.status = models::ProjectStatus::Planned;
    project.created_at = now_iso8601_utc();
    for (const auto& dir : options.input_dirs) {
        auto absolute = fs::absolute(dir, ec).lexically_normal();
        if (!absolute.has_filename() && absolute.has_parent_path()) {
            absolute = absolute.parent_path();  // "footage/" -> "footage"
        }
        if (!fs::is_directory(absolute, ec)) {
            return make_error(ErrorCode::NotFound,
                              "Folder footage " + absolute.string() + " tidak ditemukan. Periksa penulisan path-nya.");
        }
        if (path_is_within(paths.root(), absolute)) {
            return make_error(ErrorCode::InvalidArgument,
                              "Folder data TravelCut (" + paths.root().string() + ") berada di dalam folder footage " +
                                  absolute.string() +
                                  ". Folder footage harus tetap utuh, jadi pindahkan folder data dengan --data-dir.");
        }
        project.input_dirs.push_back(absolute.string());
    }
    if (auto saved = save_project(paths, project); !saved) {
        return tl::unexpected(saved.error());
    }
    return project;
}

Result<models::Project> load_project(const Paths& paths, const std::string& id) {
    if (auto valid = validate_project_id(id); !valid) {
        return tl::unexpected(valid.error());
    }
    const auto file = paths.project_file(id, models::DocumentTraits<models::Project>::file_name);
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return make_error(ErrorCode::NotFound, "Proyek \"" + id + "\" belum ada. Buat dulu dengan: travelcut new " +
                                                   id + " --input <folder footage>");
    }
    return load_document<models::Project>(file);
}

Result<void> save_project(const Paths& paths, const models::Project& project) {
    return save_document(paths.project_file(project.id, models::DocumentTraits<models::Project>::file_name), project);
}

}  // namespace tc
