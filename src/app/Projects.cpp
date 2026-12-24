#include "app/Projects.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "app/Pipeline.hpp"
#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "core/QualityChecker.hpp"
#include "core/TimeUtil.hpp"
#include "stages/QualityStage.hpp"
#include "stages/ShotStages.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::string_view kTrashSeparator = "--";

std::string status_name(models::ProjectStatus s) {
    return nlohmann::json(s).get<std::string>();
}

// "2026-12-18T10:20:30Z" -> "20261218T102030Z"
std::string compact(std::string_view timestamp) {
    std::string out;
    for (const char c : timestamp) {
        if (c != '-' && c != ':') {
            out += c;
        }
    }
    return out;
}

}  // namespace

std::vector<models::Project> list_projects(const Paths& paths) {
    std::vector<models::Project> projects;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(paths.work_dir(), ec)) {
        if (!entry.is_directory(ec) || !validate_project_id(entry.path().filename().string()).has_value()) {
            continue;
        }
        if (auto project = load_project(paths, entry.path().filename().string())) {
            projects.push_back(std::move(*project));
        }
    }
    std::ranges::sort(projects, std::ranges::greater{}, &models::Project::created_at);
    return projects;
}

Result<models::ProjectStatus> parse_project_status(std::string_view text) {
    const std::array all = {models::ProjectStatus::Planned,   models::ProjectStatus::Recorded,
                            models::ProjectStatus::Edited,    models::ProjectStatus::ReadyToUpload,
                            models::ProjectStatus::Scheduled, models::ProjectStatus::Published};
    const auto* const it = std::ranges::find_if(all, [&](auto s) { return status_name(s) == text; });
    if (it == all.end()) {
        return make_error(ErrorCode::InvalidArgument,
                          std::format("Status \"{}\" tidak dikenal. Pilihan: rencana, direkam, diedit, siap_upload, "
                                      "terjadwal, tayang.",
                                      text));
    }
    return *it;
}

Result<models::Project> change_project_status(const Paths& paths, const std::string& project_id,
                                              models::ProjectStatus status) {
    auto project = load_project(paths, project_id);
    if (!project) {
        return tl::unexpected(project.error());
    }
    if (status == models::ProjectStatus::ReadyToUpload || status == models::ProjectStatus::Scheduled) {
        // Only a video that passed the quality check of its final render may be uploaded.
        auto report = load_document<models::QualityReport>(
            paths.project_file(project_id, models::DocumentTraits<models::QualityReport>::file_name));
        if (!report || report->preview || report->format != project->format ||
            !quality_report_current(paths, project_id, project->format, false)) {
            return make_error(ErrorCode::Validation,
                              std::format("Status {} butuh hasil pemeriksa kualitas terbaru untuk video akhir. "
                                          "Jalankan dulu: travelcut check {}",
                                          status_name(status), project_id));
        }
        if (const auto c = count_findings(report->findings); c.red > 0) {
            return make_error(ErrorCode::Validation,
                              std::format("Status {} ditolak: pemeriksa kualitas masih menemukan {} temuan merah. "
                                          "Lihat dan perbaiki dengan: travelcut check {}",
                                          status_name(status), c.red, project_id));
        }
    }
    project->status = status;
    if (status == models::ProjectStatus::Published && !project->upload_date) {
        project->upload_date = today_utc();
    }
    if (auto saved = save_project(paths, *project); !saved) {
        return tl::unexpected(saved.error());
    }
    if (status == models::ProjectStatus::Published) {
        // Teaches the next shot list which shots this channel really uses. Not fatal: the status
        // change is what the user asked for.
        (void)record_shot_history(paths, project_id);
    }
    return *project;
}

Result<TrashEntry> trash_project(const Paths& paths, const std::string& project) {
    if (auto valid = validate_project_id(project); !valid) {
        return tl::unexpected(valid.error());
    }
    const auto dir = paths.project_dir(project);
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        return make_error(ErrorCode::NotFound, "Proyek " + project + " tidak ditemukan.");
    }
    {
        auto lock = lock_project(paths, project);
        if (!lock) {
            return tl::unexpected(lock.error());
        }
    }
    TrashEntry entry;
    entry.project = project;
    entry.deleted_at = now_iso8601_utc();
    entry.entry = project + std::string(kTrashSeparator) + compact(entry.deleted_at);
    fs::create_directories(paths.trash_dir(), ec);
    for (int k = 2; fs::exists(paths.trash_dir() / entry.entry, ec); ++k) {
        entry.entry = std::format("{}{}{}-{}", project, kTrashSeparator, compact(entry.deleted_at), k);
    }
    fs::rename(dir, paths.trash_dir() / entry.entry, ec);
    if (ec) {
        return make_error(ErrorCode::Io,
                          "Proyek " + project +
                              " tidak bisa dipindahkan ke tempat sampah. Tutup program yang "
                              "sedang membuka file proyek itu, lalu coba lagi.",
                          ec.message());
    }
    return entry;
}

std::vector<TrashEntry> list_trash(const Paths& paths) {
    std::vector<TrashEntry> entries;
    std::error_code ec;
    for (const auto& item : fs::directory_iterator(paths.trash_dir(), ec)) {
        const auto name = item.path().filename().string();
        const auto at = name.rfind(kTrashSeparator);
        if (!item.is_directory(ec) || at == std::string::npos) {
            continue;
        }
        const auto stamp = name.substr(at + kTrashSeparator.size());
        std::string when = stamp;
        constexpr std::size_t kCompactLength = 16;  // 20261218T102030Z
        if (stamp.size() >= kCompactLength) {
            when =
                std::format("{}-{}-{}T{}:{}:{}Z", stamp.substr(0, 4), stamp.substr(4, 2), stamp.substr(6, 2),  // NOLINT
                            stamp.substr(9, 2), stamp.substr(11, 2), stamp.substr(13, 2));                     // NOLINT
        }
        entries.push_back({name, name.substr(0, at), when});
    }
    std::ranges::sort(entries, std::ranges::greater{}, &TrashEntry::deleted_at);
    return entries;
}

Result<models::Project> restore_project(const Paths& paths, const std::string& entry) {
    const auto entries = list_trash(paths);
    const auto it = std::ranges::find(entries, entry, &TrashEntry::entry);
    if (it == entries.end()) {
        return make_error(ErrorCode::NotFound, "Tidak ada \"" + entry + "\" di tempat sampah.");
    }
    const auto target = paths.project_dir(it->project);
    std::error_code ec;
    if (fs::exists(target, ec)) {
        return make_error(ErrorCode::Conflict, "Sudah ada proyek " + it->project +
                                                   ". Ganti nama atau hapus proyek itu dulu sebelum memulihkan.");
    }
    fs::create_directories(paths.work_dir(), ec);
    fs::rename(paths.trash_dir() / entry, target, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "Proyek " + it->project + " tidak bisa dipulihkan.", ec.message());
    }
    return load_project(paths, it->project);
}

}  // namespace tc
