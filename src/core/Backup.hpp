#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/Models.hpp"

namespace tc {

constexpr int kRecommendedBackupCopies = 2;

// One original file and where it goes inside the backup folder: "<input folder name>/<path>".
struct BackupSource {
    std::filesystem::path file;
    std::string relative;
    std::uint64_t size_bytes{0};
};

// Every file in the project's (read-only) footage folders, sorted. Folders with the same name
// get a numeric suffix so they do not overwrite each other.
Result<std::vector<BackupSource>> backup_sources(const models::Project& project);

struct BackupProgress {
    std::uint64_t done_bytes{0};
    std::uint64_t total_bytes{0};
    std::string current;  // relative path
};
using BackupProgressCallback = std::function<void(const BackupProgress&)>;

struct BackupResult {
    models::BackupCopy copy;
    std::size_t copied{0};
    std::size_t already_ok{0};
};

// Copies the sources into `target` (created if needed). Each file is written as "<name>.part"
// while the source is hashed, the written file is hashed again, and only identical files are
// renamed into place. Files that are already there with the same content are skipped. Sources
// are only ever read.
Result<BackupResult> copy_with_checksum(const std::vector<BackupSource>& sources, const std::filesystem::path& target,
                                        const BackupProgressCallback& progress, const std::stop_token& stop);

struct VerifyResult {
    std::vector<std::string> missing;
    std::vector<std::string> different;
    [[nodiscard]] bool ok() const { return missing.empty() && different.empty(); }
};

// Hashes every file of a recorded copy again.
Result<VerifyResult> verify_copy(const models::BackupCopy& copy, const BackupProgressCallback& progress,
                                 const std::stop_token& stop);

// Adds or replaces (same target folder) a copy in the status.
void record_copy(models::BackupStatus& status, models::BackupCopy copy);

// Indonesian warnings: fewer than two copies, footage not in any copy, unreachable copies.
std::vector<std::string> backup_warnings(const models::BackupStatus& status, const std::vector<BackupSource>& sources);

}  // namespace tc
