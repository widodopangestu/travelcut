#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "stages/IngestStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace fs = std::filesystem;

namespace {

// Fake ffprobe answers from tests/data/ffprobe by file name; fake ffmpeg writes its output file.
struct FakeMedia {
    test::FakeProcessRunner process;
    std::map<std::string, std::string> fixture_for;  // file name -> fixture name
    int ffmpeg_runs = 0;
    bool ffmpeg_fails = false;

    FakeMedia() {
        process.handler = [this](const std::vector<std::string>& argv) -> std::optional<Result<ProcessResult>> {
            const auto& last = argv.back();
            if (argv.front() == "ffprobe") {
                const auto name = fs::path(last).filename().string();
                const auto it = fixture_for.find(name);
                if (it == fixture_for.end()) {
                    return ProcessResult{1, "", name + ": Invalid data found when processing input"};
                }
                return ProcessResult{
                    0, test::read_file(fs::path(TC_TEST_DATA_DIR) / "ffprobe" / (it->second + ".json")), ""};
            }
            if (argv.front() == "ffmpeg") {
                ++ffmpeg_runs;
                if (ffmpeg_fails) {
                    return ProcessResult{1, "", "Conversion failed!"};
                }
                test::write_file(last, "proxy");
                return ProcessResult{0, "out_time_us=1000000\nprogress=end\n", ""};
            }
            return std::nullopt;
        };
    }
};

std::vector<std::string> footage_listing(const fs::path& dir) {
    std::vector<std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        out.push_back(e.path().string() + ":" + std::to_string(e.is_regular_file() ? e.file_size() : 0));
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace

TEST_CASE("supported video files are found recursively, hidden files skipped", "[ingest]") {
    test::TempDir dir;
    for (const char* f : {"a/IMG_0001.MOV", "a/IMG_0002.mov", "b/00001.MTS", "GX010001.MP4", "c.m2ts", "notes.txt",
                          "foto.jpg", ".hidden.mp4", "a/._IMG_0001.MOV", ".Trash/x.mp4"}) {
        test::write_file(dir.path() / f, "x");
    }
    const auto files = find_videos({dir.path(), dir.path() / "a"});  // overlapping inputs are de-duplicated
    std::vector<std::string> names;
    for (const auto& f : files) {
        names.push_back(fs::relative(f, dir.path()).generic_string());
    }
    CHECK(names ==
          std::vector<std::string>{"GX010001.MP4", "a/IMG_0001.MOV", "a/IMG_0002.mov", "b/00001.MTS", "c.m2ts"});
    CHECK(find_videos({dir.path() / "tidak-ada"}).empty());
}

TEST_CASE("disk estimate covers proxies, speech audio and a margin", "[ingest]") {
    CHECK(estimate_work_bytes({}) == 512ULL * 1024 * 1024);
    const auto hour = estimate_work_bytes({3600.0});
    CHECK(hour > 1'400'000'000ULL);  // ~1.17 GB proxy + 230 MB audio + margin
    CHECK(hour < 2'200'000'000ULL);
    CHECK(estimate_work_bytes({1800.0, 1800.0}) < hour);  // audio is only kept for one clip at a time
}

TEST_CASE("ingest reads metadata, orders clips and makes proxies", "[ingest]") {
    test::StageFixture f;
    FakeMedia media;
    test::FakeSystemProbe system;
    system.disk = 500 * test::kGiB;
    test::write_file(f.footage / "IMG_0001.MOV", "iphone");
    test::write_file(f.footage / "android" / "VID_2.mp4", "android");
    test::write_file(f.footage / "00001.MTS", "mts");
    test::write_file(f.footage / "GX010001.MP4", "gopro");
    test::write_file(f.footage / "rusak.mov", "broken");
    test::write_file(f.footage / "catatan.txt", "bukan video");
    media.fixture_for = {{"IMG_0001.MOV", "iphone_portrait"},
                         {"VID_2.mp4", "android_rotate_tag"},
                         {"00001.MTS", "mts_no_time"},
                         {"GX010001.MP4", "action_cam_no_audio"}};
    const auto before = footage_listing(f.footage);

    IngestStage stage(media.process, system);
    auto ctx = f.ctx();
    CHECK(stage.name() == "ingest");
    CHECK_FALSE(stage.is_complete(ctx));
    REQUIRE(stage.run(ctx).has_value());
    CHECK(stage.is_complete(ctx));

    auto clips = load_document<models::ClipList>(f.project_dir() / "clips.json");
    REQUIRE(clips.has_value());
    REQUIRE(clips->clips.size() == 4);
    // iPhone 02:15 UTC, Android 03:00 UTC, then clips with only a file time (sorted by time, then name).
    CHECK(clips->clips[0].device == "Apple iPhone 13");
    CHECK(clips->clips[0].width == 1080);
    CHECK(clips->clips[0].height == 1920);
    CHECK(clips->clips[0].rotation == 90);
    CHECK(clips->clips[0].gps.has_value());
    CHECK(clips->clips[0].time_source == models::TimeSource::Metadata);
    CHECK(clips->clips[1].device == "Contoh Ponsel X1");
    CHECK(clips->clips[2].time_source == models::TimeSource::FileTime);
    for (const auto& c : clips->clips) {
        REQUIRE(c.proxy_path.has_value());
        CHECK(fs::exists(f.project_dir() / *c.proxy_path));
        CHECK_FALSE(fs::exists(f.project_dir() / "proxy" / (c.id + ".part.mp4")));
    }
    const auto gopro = std::ranges::find_if(clips->clips, [](const auto& c) { return c.device == "ContohCam X9"; });
    REQUIRE(gopro != clips->clips.end());
    CHECK_FALSE(gopro->has_audio);
    REQUIRE(clips->skipped.size() == 1);
    CHECK_THAT(clips->skipped[0].source_path, ContainsSubstring("rusak.mov"));

    // Proxy commands: no audio mapping for the silent clip; output never inside the footage folder.
    int with_an = 0;
    for (const auto& call : media.process.calls) {
        if (call.front() == "ffmpeg") {
            CHECK(call.back().find(f.footage.string()) == std::string::npos);
            with_an += static_cast<int>(std::ranges::count(call, std::string("-an")));
        }
    }
    CHECK(with_an == 1);
    CHECK(load_project(f.paths, f.project)->status == models::ProjectStatus::Recorded);
    CHECK(footage_listing(f.footage) == before);  // footage untouched
    CHECK_FALSE(f.progress.empty());
    CHECK(f.progress.back().percent == 100.0);

    // Re-running reuses the proxies.
    const int runs = media.ffmpeg_runs;
    REQUIRE(stage.run(ctx).has_value());
    CHECK(media.ffmpeg_runs == runs);
}

TEST_CASE("ingest applies camera clock offsets from project.json", "[ingest]") {
    test::StageFixture f;
    FakeMedia media;
    test::FakeSystemProbe system;
    test::write_file(f.footage / "IMG_0001.MOV", "x");
    test::write_file(f.footage / "VID_2.mp4", "x");
    media.fixture_for = {{"IMG_0001.MOV", "iphone_portrait"}, {"VID_2.mp4", "android_rotate_tag"}};
    auto project = load_project(f.paths, f.project);
    project->camera_offsets_s["Contoh Ponsel X1"] = -3600.0;  // its clock runs an hour ahead
    REQUIRE(save_project(f.paths, *project).has_value());
    IngestStage stage(media.process, system);
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    auto clips = load_document<models::ClipList>(f.project_dir() / "clips.json");
    CHECK(clips->clips[0].device == "Contoh Ponsel X1");
    CHECK(clips->clips[0].recorded_at_corrected == "2026-07-01T02:00:00Z");
}

TEST_CASE("ingest stops with a clear message when the disk is too full", "[ingest]") {
    test::StageFixture f;
    FakeMedia media;
    test::FakeSystemProbe system;
    system.disk = 100 * 1024 * 1024;
    test::write_file(f.footage / "IMG_0001.MOV", "x");
    media.fixture_for = {{"IMG_0001.MOV", "iphone_portrait"}};
    IngestStage stage(media.process, system);
    auto ctx = f.ctx();
    auto result = stage.run(ctx);
    REQUIRE_FALSE(result);
    CHECK_THAT(result.error().message, ContainsSubstring("Ruang disk tidak cukup"));
    CHECK_THAT(result.error().message, ContainsSubstring("--data-dir"));
    CHECK(media.ffmpeg_runs == 0);
}

TEST_CASE("ingest errors: empty folder, unreadable files, missing folder, ffmpeg failure, cancel", "[ingest]") {
    test::StageFixture f;
    FakeMedia media;
    test::FakeSystemProbe system;
    IngestStage stage(media.process, system);
    auto ctx = f.ctx();

    auto empty = stage.run(ctx);
    REQUIRE_FALSE(empty);
    CHECK_THAT(empty.error().message, ContainsSubstring("Tidak ada video"));

    test::write_file(f.footage / "rusak.mov", "x");
    auto unreadable = stage.run(ctx);
    REQUIRE_FALSE(unreadable);
    CHECK_THAT(unreadable.error().message, ContainsSubstring("Semua file video gagal dibaca"));

    test::write_file(f.footage / "IMG_0001.MOV", "x");
    media.fixture_for = {{"IMG_0001.MOV", "iphone_portrait"}};
    media.ffmpeg_fails = true;
    auto failed = stage.run(ctx);
    REQUIRE_FALSE(failed);
    CHECK(failed.error().code == ErrorCode::Process);
    CHECK(fs::is_empty(f.project_dir() / "proxy"));  // no half-written proxy left

    f.stop.request_stop();
    auto cancelled = stage.run(ctx);
    REQUIRE_FALSE(cancelled);
    CHECK(cancelled.error().code == ErrorCode::Cancelled);

    test::StageFixture g;
    fs::remove_all(g.footage);
    auto gctx = g.ctx();
    auto missing = stage.run(gctx);
    REQUIRE_FALSE(missing);
    CHECK_THAT(missing.error().message, ContainsSubstring("Sambungkan lagi"));
}

TEST_CASE("ingest refuses a work folder inside the footage folder", "[ingest]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "footage" / "data");
    REQUIRE(paths.ensure_layout().has_value());
    // create_project already refuses this, so write project.json by hand (e.g. moved folders).
    models::Project project;
    project.id = "trip";
    project.name = "trip";
    project.created_at = "2026-07-01T00:00:00Z";
    project.input_dirs = {(dir.path() / "footage").string()};
    REQUIRE(save_project(paths, project).has_value());
    test::FakeProcessRunner process;
    test::FakeSystemProbe system;
    Config config;
    auto log = std::make_shared<spdlog::logger>("t", std::make_shared<spdlog::sinks::null_sink_mt>());
    StageContext ctx{paths, config, "trip", *log, nullptr, {}};
    IngestStage stage(process, system);
    auto result = stage.run(ctx);
    REQUIRE_FALSE(result);
    CHECK_THAT(result.error().message, ContainsSubstring("di dalam folder footage"));
    CHECK(process.calls.empty());
}
