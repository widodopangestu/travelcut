#include "core/Diagnose.hpp"

#include <algorithm>
#include <system_error>

#include "core/JsonFile.hpp"
#include "core/TimeUtil.hpp"
#include "core/Version.hpp"
#include "core/Zip.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::uintmax_t kMaxFileBytes = std::uintmax_t{10} * 1024U * 1024U;

const char* const kManifest =
    "Paket diagnosis TravelCut\n"
    "=========================\n"
    "Isi paket ini:\n"
    "- versions.json: versi TravelCut, sistem operasi, dan hasil travelcut doctor\n"
    "- settings/: config.yaml dan style.yaml\n"
    "- logs/: log program\n"
    "- project/: log, worklog.json, dan jobs.json satu proyek (jika dipilih)\n\n"
    "TIDAK disertakan: footage, audio, musik, transkrip, kamus istilah, perpustakaan lokasi,\n"
    "brief, model, dan file pribadi lain. Path folder rumah diganti \"~\", folder data diganti\n"
    "\"<DATA>\", nama anggota keluarga diganti perannya, dan alamat e-mail disensor.\n";

std::string platform_name() {
    switch (current_platform()) {
    case Platform::Windows:
        return "windows";
    case Platform::MacOS:
        return "macos";
    case Platform::Linux:
        return "linux";
    }
    return "unknown";
}

// Adds every regular file under `dir` (sorted, size-limited) as <prefix>/<relative path>.
void add_tree(ZipWriter& zip, std::vector<std::string>& entries, const fs::path& dir, const std::string& prefix,
              const RedactionRules& rules) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        return;
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec)) {
            files.push_back(it->path());
        }
    }
    std::ranges::sort(files);
    for (const auto& file : files) {
        const std::string name = prefix + "/" + fs::relative(file, dir, ec).generic_string();
        if (fs::file_size(file, ec) > kMaxFileBytes) {
            entries.push_back(name + " (dilewati: lebih dari 10 MB)");
            continue;
        }
        if (auto text = read_text_file(file)) {
            zip.add(name, redact(*text, rules));
            entries.push_back(name);
        }
    }
}

void add_file(ZipWriter& zip, std::vector<std::string>& entries, const fs::path& file, const std::string& name,
              const RedactionRules& rules) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        return;
    }
    if (auto text = read_text_file(file)) {
        zip.add(name, redact(*text, rules));
        entries.push_back(name);
    }
}

}  // namespace

Result<DiagnoseSummary> create_diagnostic_bundle(const Paths& paths, const std::optional<std::string>& project,
                                                 const DoctorReport& doctor, const RedactionRules& rules,
                                                 const fs::path& output) {
    if (project) {
        if (auto valid = validate_project_id(*project); !valid) {
            return tl::unexpected(valid.error());
        }
        std::error_code ec;
        if (!fs::is_directory(paths.project_dir(*project), ec)) {
            return make_error(ErrorCode::NotFound, "Proyek \"" + *project + "\" tidak ditemukan di folder data.");
        }
    }

    ZipWriter zip;
    std::vector<std::string> entries;
    zip.add("MANIFEST.txt", kManifest);
    entries.emplace_back("MANIFEST.txt");

    const nlohmann::json versions = {{"travelcut_version", kVersion},
                                     {"platform", platform_name()},
                                     {"created_at", now_iso8601_utc()},
                                     {"doctor", doctor.to_json()}};
    constexpr int kIndent = 2;
    zip.add("versions.json", redact(versions.dump(kIndent), rules));
    entries.emplace_back("versions.json");

    add_file(zip, entries, paths.config_file(), "settings/config.yaml", rules);
    add_file(zip, entries, paths.style_file(), "settings/style.yaml", rules);
    add_tree(zip, entries, paths.logs_dir(), "logs", rules);

    if (project) {
        const std::string prefix = "project/" + *project;
        add_tree(zip, entries, paths.project_logs_dir(*project), prefix + "/logs", rules);
        add_file(zip, entries, paths.project_file(*project, "worklog.json"), prefix + "/worklog.json", rules);
        add_file(zip, entries, paths.project_file(*project, "jobs.json"), prefix + "/jobs.json", rules);
    }

    if (auto written = zip.write(output); !written) {
        return tl::unexpected(written.error());
    }
    return DiagnoseSummary{output, entries};
}

}  // namespace tc
