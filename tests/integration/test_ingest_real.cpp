// Ingest and audio extraction with the real ffmpeg on synthetic clips (testsrc/sine).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/Document.hpp"
#include "services/FFmpeg.hpp"
#include "stages/IngestStage.hpp"
#include "stages/TranscribeStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Approx;
namespace fs = std::filesystem;

namespace {

void ffmpeg(std::vector<std::string> args) {
    ReprocProcessRunner runner;
    args.insert(args.begin(), {"ffmpeg", "-hide_banner", "-nostdin", "-y", "-loglevel", "error"});
    auto r = runner.run(args, ProcessOptions::with_timeout(std::chrono::seconds(120)));
    REQUIRE(r.has_value());
    INFO(r->err);
    REQUIRE(r->exit_code == 0);
}

// Synthetic footage like a family trip: a rotated phone clip (MOV) with GPS and local time,
// an action cam clip without audio (MP4) and a camcorder clip (MTS).
void make_footage(const fs::path& dir, const fs::path& scratch) {
    fs::create_directories(dir / "hari-1");
    const auto phone = scratch / "phone.mov";
    ffmpeg({"-f", "lavfi", "-i", "testsrc=size=640x360:rate=30", "-f", "lavfi", "-i", "sine=frequency=440", "-t", "2",
            "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", phone.string()});
    ffmpeg({"-display_rotation", "90", "-i", phone.string(), "-c", "copy", "-movflags", "use_metadata_tags",
            "-metadata", "com.apple.quicktime.creationdate=2026-07-01T09:00:10+0700", "-metadata",
            "com.apple.quicktime.make=Apple", "-metadata", "com.apple.quicktime.model=iPhone Contoh", "-metadata",
            "com.apple.quicktime.location.ISO6709=-08.0123+110.4567+012.000/",
            (dir / "hari-1" / "IMG_0002.MOV").string()});
    ffmpeg({"-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=25", "-t", "1.5", "-c:v", "libx264", "-pix_fmt",
            "yuv420p", "-metadata", "creation_time=2026-07-01T02:00:00Z", (dir / "GX010001.MP4").string()});
    ffmpeg({"-f", "lavfi", "-i", "testsrc=size=1280x720:rate=25", "-f", "lavfi", "-i", "sine=frequency=880", "-t",
            "1.5", "-c:v", "mpeg2video", "-c:a", "mp2", "-f", "mpegts", (dir / "00001.MTS").string()});
}

// moov must come before mdat so browsers can start playing the proxy immediately.
bool is_faststart(const fs::path& file) {
    const auto data = test::read_file(file);
    const auto moov = data.find("moov");
    const auto mdat = data.find("mdat");
    return moov != std::string::npos && mdat != std::string::npos && moov < mdat;
}

}  // namespace

TEST_CASE("ingest real footage: metadata, order, 540p faststart proxies, footage untouched", "[ingest][ffmpeg]") {
    test::StageFixture f;
    make_footage(f.footage, f.dir.path());
    std::map<std::string, fs::file_time_type> mtimes;
    std::map<std::string, std::string> contents;
    for (const auto& e : fs::recursive_directory_iterator(f.footage)) {
        if (e.is_regular_file()) {
            mtimes[e.path().string()] = e.last_write_time();
            contents[e.path().string()] = test::read_file(e.path());
        }
    }
    // Make the footage folder read-only, like a memory card.
    fs::permissions(f.footage / "hari-1", fs::perms::owner_write, fs::perm_options::remove);
    fs::permissions(f.footage, fs::perms::owner_write, fs::perm_options::remove);

    ReprocProcessRunner process;
    const SystemProbe system;
    IngestStage stage(process, system);
    auto ctx = f.ctx();
    auto result = stage.run(ctx);
    fs::permissions(f.footage, fs::perms::owner_write, fs::perm_options::add);
    fs::permissions(f.footage / "hari-1", fs::perms::owner_write, fs::perm_options::add);
    INFO((result ? std::string() : result.error().message + " " + result.error().detail));
    REQUIRE(result.has_value());

    auto clips = load_document<models::ClipList>(f.project_dir() / "clips.json");
    REQUIRE(clips.has_value());
    REQUIRE(clips->clips.size() == 3);
    const auto& gopro = clips->clips[0];
    const auto& phone = clips->clips[1];
    const auto& mts = clips->clips[2];
    CHECK(fs::path(gopro.source_path).filename() == "GX010001.MP4");
    CHECK_FALSE(gopro.has_audio);
    CHECK(gopro.duration_s == Approx(1.5).margin(0.1));
    CHECK(phone.device == "Apple iPhone Contoh");
    CHECK(phone.recorded_at == "2026-07-01T02:00:10Z");
    CHECK(phone.rotation == 270);
    CHECK(phone.width == 360);
    CHECK(phone.height == 640);
    REQUIRE(phone.gps.has_value());
    CHECK(phone.gps->lat == Approx(-8.0123));
    CHECK(mts.time_source == models::TimeSource::FileTime);
    CHECK(mts.fps == Approx(25.0));

    FFmpegRunner probe(process, ToolsConfig{});
    for (const auto& c : clips->clips) {
        const auto proxy = f.project_dir() / *c.proxy_path;
        INFO(proxy.string());
        auto info = probe.probe(proxy);
        REQUIRE(info.has_value());
        CHECK(std::min(info->display_width(), info->display_height()) == 540);
        CHECK(info->rotation == 0);  // rotation applied, not just copied
        CHECK(info->video_codec == "h264");
        CHECK(info->has_audio == c.has_audio);
        CHECK_FALSE(info->latitude.has_value());  // GPS stripped from proxies
        CHECK(is_faststart(proxy));
    }
    CHECK(phone.height > phone.width);
    auto phone_proxy = probe.probe(f.project_dir() / *phone.proxy_path);
    CHECK(phone_proxy->display_height() == 960);

    for (const auto& [path, mtime] : mtimes) {
        CHECK((fs::last_write_time(path) == mtime));  // libc++ cannot print file times
        CHECK(test::read_file(path) == contents[path]);
    }
    std::size_t files = 0;
    for (const auto& e : fs::recursive_directory_iterator(f.footage)) {
        files += e.is_regular_file() ? 1 : 0;
    }
    CHECK(files == mtimes.size());  // nothing new written into the footage folder
}

TEST_CASE("speech audio extraction gives 16 kHz mono float samples", "[transcribe][ffmpeg]") {
    test::TempDir dir;
    const auto clip = dir.path() / "suara.mov";
    ffmpeg({"-f", "lavfi", "-i", "testsrc=size=320x240:rate=25", "-f", "lavfi", "-i",
            "sine=frequency=300:sample_rate=48000", "-t", "2", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac",
            "-ac", "2", clip.string()});
    ReprocProcessRunner process;
    FFmpegRunner runner(process, ToolsConfig{});
    std::vector<double> progress;
    const auto out = dir.path() / "suara.f32";
    REQUIRE(
        runner
            .run(
                speech_audio_args(ToolsConfig{}, clip, out), 2.0, [&](double p) { progress.push_back(p); }, {}, "uji")
            .has_value());
    auto samples = read_f32_samples(out);
    REQUIRE(samples.has_value());
    CHECK(static_cast<double>(samples->size()) / 16000.0 == Approx(2.0).margin(0.05));
    float peak = 0.0F;
    for (const float s : *samples) {
        peak = std::max(peak, std::abs(s));
    }
    CHECK(peak > 0.1F);  // lavfi sine has amplitude 1/8
    CHECK(peak <= 1.0F);
    REQUIRE_FALSE(progress.empty());
    CHECK(progress.back() == Approx(100.0));
}
