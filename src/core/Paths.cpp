#include "core/Paths.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace tc {

Platform current_platform() {
#if defined(_WIN32)
    return Platform::Windows;
#elif defined(__APPLE__)
    return Platform::MacOS;
#else
    return Platform::Linux;
#endif
}

EnvLookup system_env() {
    return [](std::string_view name) -> std::optional<std::string> {
        const std::string key(name);
        const char* value = std::getenv(key.c_str());  // NOLINT(concurrency-mt-unsafe): read-only at startup
        if (value == nullptr || *value == '\0') {
            return std::nullopt;
        }
        return std::string(value);
    };
}

Result<fs::path> default_data_dir(Platform platform, const EnvLookup& env) {
    switch (platform) {
    case Platform::Windows:
        if (auto appdata = env("APPDATA")) {
            return fs::path(*appdata) / "TravelCut";
        }
        return make_error(ErrorCode::NotFound,
                          "Folder data tidak bisa ditentukan karena variabel APPDATA kosong. "
                          "Pilih lokasi sendiri dengan --data-dir.");
    case Platform::MacOS:
        if (auto home = env("HOME")) {
            return fs::path(*home) / "Library" / "Application Support" / "TravelCut";
        }
        break;
    case Platform::Linux:
        if (auto xdg = env("XDG_DATA_HOME")) {
            return fs::path(*xdg) / "travelcut";
        }
        if (auto home = env("HOME")) {
            return fs::path(*home) / ".local" / "share" / "travelcut";
        }
        break;
    }
    return make_error(ErrorCode::NotFound,
                      "Folder data tidak bisa ditentukan karena variabel HOME kosong. "
                      "Pilih lokasi sendiri dengan --data-dir.");
}

Result<fs::path> resolve_data_dir(const std::optional<fs::path>& cli_override, Platform platform,
                                  const EnvLookup& env) {
    if (cli_override && !cli_override->empty()) {
        return fs::absolute(*cli_override);
    }
    if (auto from_env = env("TRAVELCUT_DATA_DIR")) {
        return fs::absolute(fs::path(*from_env));
    }
    return default_data_dir(platform, env);
}

Result<void> validate_project_id(std::string_view id) {
    constexpr std::size_t kMaxLength = 64;
    const auto valid_char = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    };
    const bool ok = !id.empty() && id.size() <= kMaxLength && valid_char(id.front()) && id.front() != '-' &&
                    id.front() != '_' && std::ranges::all_of(id, valid_char);
    if (!ok) {
        return make_error(ErrorCode::InvalidArgument,
                          "Nama proyek \"" + std::string(id) +
                              "\" tidak valid. Pakai huruf kecil, angka, tanda - atau _, maksimal 64 karakter, "
                              "contoh: pantai-sawarna-2026.");
    }
    return {};
}

Paths::Paths(fs::path root) : root_(std::move(root)) {}

fs::path Paths::project_dir(std::string_view project) const {
    return work_dir() / fs::path(std::string(project));
}

fs::path Paths::project_logs_dir(std::string_view project) const {
    return project_dir(project) / "logs";
}

fs::path Paths::project_file(std::string_view project, std::string_view name) const {
    return project_dir(project) / fs::path(std::string(name));
}

Result<void> Paths::ensure_layout() const {
    for (const auto& dir : {root_, data_dir(), models_dir(), music_dir(), music_dir() / "inbox", music_library_dir(),
                            brand_dir(), logs_dir(), work_dir()}) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) {
            return make_error(ErrorCode::Io,
                              "Folder " + dir.string() +
                                  " tidak bisa dibuat. Periksa izin folder atau pilih lokasi lain dengan --data-dir.",
                              ec.message());
        }
    }
    return {};
}

namespace {

bool is_safe_relative(const fs::path& rel) {
    if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) {
        return false;
    }
    return std::ranges::none_of(rel, [](const fs::path& part) { return part == ".."; });
}

}  // namespace

Result<std::vector<fs::path>> Paths::install_defaults(std::span<const EmbeddedFile> files) const {
    std::vector<fs::path> copied;
    for (const auto& file : files) {
        const fs::path rel = fs::path(std::string(file.path)).lexically_normal();
        if (!is_safe_relative(rel)) {
            return make_error(ErrorCode::Internal, "File bawaan memiliki path yang tidak aman.",
                              std::string(file.path));
        }
        const fs::path target = root_ / rel;
        std::error_code ec;
        if (fs::exists(target, ec)) {
            continue;  // never overwrite the user's own copy
        }
        fs::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary);
        const auto text = file.text();
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) {
            return make_error(ErrorCode::Io, "File bawaan " + rel.generic_string() + " tidak bisa disalin ke " +
                                                 root_.string() + ". Periksa izin folder dan ruang disk.");
        }
        copied.push_back(rel);
    }
    return copied;
}

}  // namespace tc
