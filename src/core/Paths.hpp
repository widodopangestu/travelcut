#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Embedded.hpp"
#include "core/Error.hpp"

namespace tc {

enum class Platform { Linux, Windows, MacOS };

Platform current_platform();

// Looks up an environment variable; injectable so every platform can be tested anywhere.
using EnvLookup = std::function<std::optional<std::string>(std::string_view)>;
EnvLookup system_env();

// Per-OS default location of the user data folder <DATA>.
Result<std::filesystem::path> default_data_dir(Platform platform, const EnvLookup& env);

// Resolution order: --data-dir, then TRAVELCUT_DATA_DIR, then the per-OS default.
Result<std::filesystem::path> resolve_data_dir(const std::optional<std::filesystem::path>& cli_override,
                                               Platform platform, const EnvLookup& env);

// Project ids become folder names under work/, so they are restricted to a safe slug.
Result<void> validate_project_id(std::string_view id);

// Every user-data path goes through this class; nothing is ever written inside the repo.
class Paths {
public:
    explicit Paths(std::filesystem::path root);

    [[nodiscard]] const std::filesystem::path& root() const { return root_; }
    [[nodiscard]] std::filesystem::path config_file() const { return root_ / "config.yaml"; }
    [[nodiscard]] std::filesystem::path style_file() const { return root_ / "style.yaml"; }
    [[nodiscard]] std::filesystem::path data_dir() const { return root_ / "data"; }
    [[nodiscard]] std::filesystem::path glossary_file() const { return data_dir() / "glossary.yaml"; }
    [[nodiscard]] std::filesystem::path quality_file() const { return data_dir() / "quality.yaml"; }
    [[nodiscard]] std::filesystem::path safe_zones_file() const { return data_dir() / "safe_zones.yaml"; }
    [[nodiscard]] std::filesystem::path models_dir() const { return root_ / "models"; }
    [[nodiscard]] std::filesystem::path music_dir() const { return root_ / "music"; }
    [[nodiscard]] std::filesystem::path music_library_dir() const { return music_dir() / "library"; }
    [[nodiscard]] std::filesystem::path music_library_file() const { return music_dir() / "music_library.json"; }
    [[nodiscard]] std::filesystem::path music_history_file() const { return data_dir() / "music_history.json"; }
    [[nodiscard]] std::filesystem::path brand_dir() const { return root_ / "brand"; }
    [[nodiscard]] std::filesystem::path logs_dir() const { return root_ / "logs"; }
    [[nodiscard]] std::filesystem::path work_dir() const { return root_ / "work"; }
    // Archived projects (travelcut archive): <DATA>/archive/<project>/
    [[nodiscard]] std::filesystem::path archive_dir() const { return root_ / "archive"; }
    // Projects deleted from the GUI, restorable: <DATA>/trash/<project>--<time>/
    [[nodiscard]] std::filesystem::path trash_dir() const { return root_ / "trash"; }
    // Server state: token, TLS certificates (Fase 7A).
    [[nodiscard]] std::filesystem::path server_dir() const { return root_ / "server"; }
    // Shared by every TravelCut process so GPU work never overlaps.
    [[nodiscard]] std::filesystem::path gpu_lock_file() const { return root_ / "gpu.lock"; }
    [[nodiscard]] std::filesystem::path fewshot_dir() const { return data_dir() / "fewshot"; }
    [[nodiscard]] std::filesystem::path eval_history_file() const { return data_dir() / "eval_history.json"; }
    [[nodiscard]] std::filesystem::path shot_templates_dir() const { return data_dir() / "shot_templates"; }
    [[nodiscard]] std::filesystem::path locations_file() const { return data_dir() / "locations.json"; }
    [[nodiscard]] std::filesystem::path shot_history_file() const { return data_dir() / "shot_history.json"; }
    [[nodiscard]] std::filesystem::path reviews_file() const { return data_dir() / "reviews.json"; }

    // Callers must validate `project` with validate_project_id() first.
    [[nodiscard]] std::filesystem::path project_dir(std::string_view project) const;
    [[nodiscard]] std::filesystem::path project_logs_dir(std::string_view project) const;
    [[nodiscard]] std::filesystem::path project_file(std::string_view project, std::string_view name) const;

    // Creates the folder layout of <DATA>.
    [[nodiscard]] Result<void> ensure_layout() const;

    // Copies embedded defaults into <DATA> 1:1, never overwriting a file that already exists.
    // Returns the files that were copied.
    [[nodiscard]] Result<std::vector<std::filesystem::path>> install_defaults(
        std::span<const EmbeddedFile> files) const;

private:
    std::filesystem::path root_;
};

}  // namespace tc
