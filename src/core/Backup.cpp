#include "core/Backup.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <map>
#include <set>

#include "core/Sha256.hpp"
#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::size_t kChunk = 1U << 20U;  // 1 MiB

bool is_inside(const fs::path& child, const fs::path& parent) {
    std::error_code ec;
    const auto c = fs::weakly_canonical(child, ec);
    const auto p = fs::weakly_canonical(parent, ec);
    const auto rel = c.lexically_relative(p);
    return !rel.empty() && *rel.begin() != "..";
}

// The footage folder a source came from: its path minus the parts of `relative` after the
// folder name.
fs::path source_root(const BackupSource& s) {
    fs::path root = s.file;
    const fs::path rel(s.relative);
    for (auto it = std::next(rel.begin()); it != rel.end(); ++it) {
        root = root.parent_path();
    }
    return root;
}

// Copies `from` to `to`, returning the SHA-256 of the bytes read.
Result<std::string> copy_hashing(const fs::path& from, const fs::path& to, std::uint64_t& done,
                                 const std::function<void()>& tick, const std::stop_token& stop) {
    std::ifstream in(from, std::ios::binary);
    if (!in) {
        return make_error(ErrorCode::Io, "File " + from.string() + " tidak bisa dibaca.");
    }
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) {
        return make_error(ErrorCode::Io, "File " + to.string() + " tidak bisa ditulis. Periksa izin folder tujuan.");
    }
    Sha256 hash;
    std::vector<char> buffer(kChunk);
    while (in) {
        if (stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Backup dibatalkan.");
        }
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto got = in.gcount();
        if (got > 0) {
            hash.update(std::string_view(buffer.data(), static_cast<std::size_t>(got)));
            out.write(buffer.data(), got);
            done += static_cast<std::uint64_t>(got);
            tick();
        }
    }
    out.flush();
    if (in.bad() || !out) {
        return make_error(ErrorCode::Io,
                          "Gagal menyalin " + from.filename().string() + ". Disk tujuan mungkin penuh atau terlepas.");
    }
    return hash.hex();
}

}  // namespace

Result<std::vector<BackupSource>> backup_sources(const models::Project& project) {
    std::vector<BackupSource> out;
    std::map<std::string, int> used_names;
    for (const auto& dir_text : project.input_dirs) {
        const fs::path dir(dir_text);
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            return make_error(ErrorCode::NotFound, "Folder footage " + dir.string() +
                                                       " tidak ditemukan. Sambungkan lagi disk-nya, lalu ulangi.");
        }
        std::string name = dir.filename().empty() ? dir.parent_path().filename().string() : dir.filename().string();
        if (const int n = ++used_names[name]; n > 1) {
            name += "-" + std::to_string(n);
        }
        std::vector<BackupSource> files;
        for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) {
                return make_error(ErrorCode::Io, "Folder " + dir.string() + " tidak bisa dibaca.", ec.message());
            }
            if (!it->is_regular_file(ec)) {
                continue;
            }
            const auto rel = it->path().lexically_relative(dir).generic_string();
            if (rel.find(":Zone.Identifier") != std::string::npos) {
                continue;  // Windows download marker, not footage
            }
            std::string relative = name;
            relative += '/';
            relative += rel;
            files.push_back({it->path(), std::move(relative), it->file_size(ec)});
        }
        std::ranges::sort(files, {}, &BackupSource::relative);
        out.insert(out.end(), files.begin(), files.end());
    }
    return out;
}

Result<BackupResult> copy_with_checksum(const std::vector<BackupSource>& sources, const fs::path& target,
                                        const BackupProgressCallback& progress, const std::stop_token& stop) {
    // Nothing may ever be written inside a footage folder (it is read-only), and a copy must
    // never land on its own original.
    for (const auto& s : sources) {
        const auto root = source_root(s);
        if (is_inside(target / s.relative, root) || is_inside(target, root)) {
            return make_error(ErrorCode::InvalidArgument, "Folder tujuan backup " + target.string() +
                                                              " akan menulis ke dalam folder footage " + root.string() +
                                                              ". Pilih folder lain, sebaiknya di disk lain.");
        }
    }
    std::error_code ec;
    fs::create_directories(target, ec);
    if (ec) {
        return make_error(ErrorCode::Io,
                          "Folder tujuan " + target.string() + " tidak bisa dibuat. Periksa disk dan izinnya.",
                          ec.message());
    }
    std::uint64_t total = 0;
    for (const auto& s : sources) {
        total += s.size_bytes;
    }
    if (const auto space = fs::space(target, ec); !ec && space.available < total) {
        // Files already backed up need no new space; only refuse when it can never fit.
        std::uint64_t present = 0;
        for (const auto& s : sources) {
            if (fs::file_size(target / s.relative, ec) == s.size_bytes && !ec) {
                present += s.size_bytes;
            }
        }
        if (space.available + present < total) {
            return make_error(ErrorCode::Io,
                              std::format("Ruang di {} tidak cukup: perlu {:.1f} GB, tersedia {:.1f} GB.",
                                          target.string(), static_cast<double>(total - present) / 1e9,  // NOLINT
                                          static_cast<double>(space.available) / 1e9));                 // NOLINT
        }
    }

    BackupResult result;
    result.copy.target_dir = fs::absolute(target).lexically_normal().string();
    result.copy.created_at = now_iso8601_utc();
    std::uint64_t done = 0;
    for (const auto& s : sources) {
        const auto tick = [&] {
            if (progress) {
                progress({done, total, s.relative});
            }
        };
        tick();
        const auto dst = target / s.relative;
        fs::create_directories(dst.parent_path(), ec);
        std::string digest;
        if (fs::exists(dst, ec) && fs::file_size(dst, ec) == s.size_bytes) {
            auto src_hash = sha256_file(s.file);
            auto dst_hash = sha256_file(dst);
            if (!src_hash) {
                return tl::unexpected(src_hash.error());
            }
            if (dst_hash && *dst_hash == *src_hash) {
                digest = *src_hash;
                ++result.already_ok;
                done += s.size_bytes;
            }
        }
        if (digest.empty()) {
            const fs::path part = dst.string() + ".part";
            auto copied = copy_hashing(s.file, part, done, tick, stop);
            if (!copied) {
                fs::remove(part, ec);
                return tl::unexpected(copied.error());
            }
            auto written = sha256_file(part);
            if (!written || *written != *copied) {
                fs::remove(part, ec);
                return make_error(ErrorCode::Io, "Salinan " + s.relative +
                                                     " berbeda dari aslinya (checksum tidak cocok). Disk tujuan "
                                                     "mungkin rusak; coba disk lain.");
            }
            fs::rename(part, dst, ec);
            if (ec) {
                return make_error(ErrorCode::Io, "Salinan " + dst.string() + " tidak bisa disimpan.", ec.message());
            }
            digest = *copied;
            ++result.copied;
        }
        result.copy.files.push_back({s.relative, s.size_bytes, digest});
    }
    result.copy.verified_at = now_iso8601_utc();  // every file was hashed after writing
    if (progress) {
        progress({total, total, ""});
    }
    return result;
}

Result<VerifyResult> verify_copy(const models::BackupCopy& copy, const BackupProgressCallback& progress,
                                 const std::stop_token& stop) {
    std::error_code ec;
    if (!fs::is_directory(copy.target_dir, ec)) {
        return make_error(ErrorCode::NotFound,
                          "Folder backup " + copy.target_dir + " tidak ditemukan. Sambungkan disk-nya, lalu ulangi.");
    }
    VerifyResult out;
    std::uint64_t total = 0;
    std::uint64_t done = 0;
    for (const auto& f : copy.files) {
        total += f.size_bytes;
    }
    for (const auto& f : copy.files) {
        if (stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Verifikasi dibatalkan.");
        }
        if (progress) {
            progress({done, total, f.relative_path});
        }
        const auto file = fs::path(copy.target_dir) / f.relative_path;
        if (!fs::is_regular_file(file, ec)) {
            out.missing.push_back(f.relative_path);
        } else if (auto h = sha256_file(file); !h || *h != f.sha256) {
            out.different.push_back(f.relative_path);
        }
        done += f.size_bytes;
    }
    return out;
}

void record_copy(models::BackupStatus& status, models::BackupCopy copy) {
    std::erase_if(status.copies, [&](const auto& c) { return c.target_dir == copy.target_dir; });
    status.copies.push_back(std::move(copy));
}

std::vector<std::string> backup_warnings(const models::BackupStatus& status, const std::vector<BackupSource>& sources) {
    std::vector<std::string> out;
    const auto count = static_cast<int>(status.copies.size());
    if (count < kRecommendedBackupCopies) {
        out.push_back(
            std::format("Footage baru punya {} salinan cadangan; disarankan minimal {} (misalnya HDD "
                        "eksternal dan satu salinan di tempat lain). Jalankan: travelcut backup <proyek> "
                        "--to <folder>",
                        count, kRecommendedBackupCopies));
    }
    for (const auto& copy : status.copies) {
        std::set<std::string> in_copy;
        for (const auto& f : copy.files) {
            in_copy.insert(f.relative_path);
        }
        const auto missing =
            std::ranges::count_if(sources, [&](const auto& s) { return !in_copy.contains(s.relative); });
        if (missing > 0) {
            out.push_back(std::format("{} file footage belum ada di salinan {}. Jalankan backup lagi ke folder itu.",
                                      missing, copy.target_dir));
        }
    }
    return out;
}

}  // namespace tc
