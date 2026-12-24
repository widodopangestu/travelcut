#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Backup.hpp"
#include "core/Sha256.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

struct Fixture {
    test::TempDir dir;
    fs::path day1 = dir.path() / "kartu1" / "DCIM";
    fs::path day2 = dir.path() / "kartu2" / "DCIM";
    models::Project project;

    Fixture() {
        test::write_file(day1 / "IMG_0001.MOV", std::string(3000, 'a'));
        test::write_file(day1 / "sub" / "IMG_0002.MOV", "isi klip dua");
        test::write_file(day1 / "IMG_0001.MOV:Zone.Identifier", "[ZoneTransfer]");
        test::write_file(day2 / "GOPR0003.MP4", "klip gopro");
        project.id = "trip";
        project.input_dirs = {day1.string(), day2.string()};
    }
};

}  // namespace

TEST_CASE("backup sources list every footage file once, with unique folder names", "[backup]") {
    Fixture f;
    auto sources = backup_sources(f.project);
    REQUIRE(sources.has_value());
    REQUIRE(sources->size() == 3);
    CHECK((*sources)[0].relative == "DCIM/IMG_0001.MOV");
    CHECK((*sources)[0].size_bytes == 3000);
    CHECK((*sources)[1].relative == "DCIM/sub/IMG_0002.MOV");
    CHECK((*sources)[2].relative == "DCIM-2/GOPR0003.MP4");

    f.project.input_dirs.emplace_back((f.dir.path() / "hilang").string());
    auto missing = backup_sources(f.project);
    REQUIRE_FALSE(missing.has_value());
    CHECK_THAT(missing.error().message, ContainsSubstring("Sambungkan lagi"));
}

TEST_CASE("backup copies with checksums, resumes, and never touches the originals", "[backup]") {
    Fixture f;
    const auto sources = *backup_sources(f.project);
    const auto before = test::read_file(f.day1 / "IMG_0001.MOV");
    const auto target = f.dir.path() / "hdd" / "trip";
    std::vector<BackupProgress> seen;
    auto first = copy_with_checksum(sources, target, [&](const BackupProgress& p) { seen.push_back(p); }, {});
    REQUIRE(first.has_value());
    CHECK(first->copied == 3);
    CHECK(first->already_ok == 0);
    CHECK(test::read_file(target / "DCIM/sub/IMG_0002.MOV") == "isi klip dua");
    CHECK(first->copy.files[0].sha256 == sha256_hex(std::string(3000, 'a')));
    CHECK(first->copy.verified_at.has_value());
    CHECK_FALSE(fs::exists(target / "DCIM/IMG_0001.MOV.part"));
    CHECK(seen.back().done_bytes == seen.back().total_bytes);
    CHECK(test::read_file(f.day1 / "IMG_0001.MOV") == before);

    test::write_file(target / "DCIM-2/GOPR0003.MP4", "klip GOPRO");  // same size, different content
    auto second = copy_with_checksum(sources, target, {}, {});
    REQUIRE(second.has_value());
    CHECK(second->already_ok == 2);
    CHECK(second->copied == 1);
    CHECK(test::read_file(target / "DCIM-2/GOPR0003.MP4") == "klip gopro");
}

TEST_CASE("backup refuses to write into a footage folder", "[backup]") {
    Fixture f;
    const auto sources = *backup_sources(f.project);
    auto inside = copy_with_checksum(sources, f.day1 / "cadangan", {}, {});
    REQUIRE_FALSE(inside.has_value());
    CHECK_THAT(inside.error().message, ContainsSubstring("folder footage"));
    // The parent of a footage folder would put the copy on top of the originals.
    auto parent = copy_with_checksum(sources, f.dir.path() / "kartu1", {}, {});
    REQUIRE_FALSE(parent.has_value());
    CHECK_FALSE(fs::exists(f.day1 / "cadangan"));
    CHECK(test::read_file(f.day1 / "IMG_0001.MOV") == std::string(3000, 'a'));

    std::stop_source stop;
    stop.request_stop();
    auto cancelled = copy_with_checksum(sources, f.dir.path() / "hdd", {}, stop.get_token());
    REQUIRE_FALSE(cancelled.has_value());
    CHECK(cancelled.error().code == ErrorCode::Cancelled);
}

TEST_CASE("verify finds missing and changed files", "[backup]") {
    Fixture f;
    const auto sources = *backup_sources(f.project);
    const auto target = f.dir.path() / "hdd" / "trip";
    auto copy = copy_with_checksum(sources, target, {}, {})->copy;
    auto ok = verify_copy(copy, {}, {});
    REQUIRE(ok.has_value());
    CHECK(ok->ok());
    fs::remove(target / "DCIM/sub/IMG_0002.MOV");
    test::write_file(target / "DCIM-2/GOPR0003.MP4", "rusak");
    auto bad = verify_copy(copy, {}, {});
    REQUIRE(bad.has_value());
    CHECK(bad->missing == std::vector<std::string>{"DCIM/sub/IMG_0002.MOV"});
    CHECK(bad->different == std::vector<std::string>{"DCIM-2/GOPR0003.MP4"});
    copy.target_dir = (f.dir.path() / "dicabut").string();
    CHECK(verify_copy(copy, {}, {}).error().code == ErrorCode::NotFound);
}

TEST_CASE("backup status warns about too few copies and new footage", "[backup]") {
    Fixture f;
    auto sources = *backup_sources(f.project);
    models::BackupStatus status;
    auto warnings = backup_warnings(status, sources);
    REQUIRE(warnings.size() == 1);
    CHECK_THAT(warnings[0], ContainsSubstring("0 salinan"));

    auto copy = copy_with_checksum(sources, f.dir.path() / "hdd1", {}, {})->copy;
    record_copy(status, copy);
    record_copy(status, copy);  // same folder: replaced
    CHECK(status.copies.size() == 1);
    record_copy(status, copy_with_checksum(sources, f.dir.path() / "hdd2", {}, {})->copy);
    CHECK(backup_warnings(status, sources).empty());

    test::write_file(f.day2 / "GOPR0004.MP4", "klip baru");
    sources = *backup_sources(f.project);
    warnings = backup_warnings(status, sources);
    REQUIRE(warnings.size() == 2);
    CHECK_THAT(warnings[0], ContainsSubstring("1 file footage belum ada"));
}
