#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <opencv2/imgproc.hpp>

#include "core/ImageSize.hpp"
#include "core/QualityChecker.hpp"
#include "core/QualityStandard.hpp"
#include "core/Subtitles.hpp"
#include "core/ThumbnailReadability.hpp"
#include "services/QualityProbe.hpp"
#include "services/RenderArgs.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using models::FindingLevel;

namespace {

// A clean 60 s video in three chapters that passes every rule.
struct Clean {
    models::RenderInfo render;
    VideoFormat format;
    models::EditPlan plan;
    models::ClipList clips;
    models::Transcript transcript;
    models::YoutubeMetadata youtube;
    models::ThumbnailSet thumbs;
    models::MusicPlan music;
    models::MusicLibrary library;
    QualityInputs in;

    Clean() {
        format.id = "uji";
        format.aspect = "16:9";
        format.end_screen_s = 20.0;
        render.format = "uji";
        render.duration_s = 60.0;
        render.width = 1920;
        render.height = 1080;
        render.plan_hash = "p1";
        render.end_screen_s = 20.0;
        render.sections = {{"hook", "Pembuka", 0, 10}, {"isi", "Main", 9.5, 35}, {"penutup", "Pulang", 34.5, 60}};
        render.segments = {{"s1", "a", 0, 10}, {"s2", "b", 9.5, 17}, {"s3", "a", 17, 35}, {"s4", "c", 34.5, 60}};
        render.overlays = {{"teks_lokasi", "Pantai Contohsari", 10.0, 14.0, 115, 870, 600, 60, 1}};
        render.subtitles = "output/x.srt";
        models::Segment seg;
        for (const auto& [id, clip, a, b] : std::vector<std::tuple<std::string, std::string, double, double>>{
                 {"s1", "a", 0, 10}, {"s2", "b", 0, 7.5}, {"s3", "a", 20, 38}, {"s4", "c", 0, 25.5}}) {
            seg.id = id;
            seg.clip_id = clip;
            seg.start_s = a;
            seg.end_s = b;
            plan.sections.push_back({id, id, "", "", {seg}});
        }
        // s3 (18 s) and s4 have speech, so only s2 is B-roll (7.5 s).
        transcript.clips = {{"a", {{0.0, 9.0, "halo", {}}, {20.0, 37.0, "lihat", {}}}},
                            {"c", {{0.0, 20.0, "dadah", {}}}}};
        clips.clips.resize(3);
        clips.clips[0].id = "a";
        clips.clips[1].id = "b";
        clips.clips[2].id = "c";
        for (auto& c : clips.clips) {
            c.width = 1920;
            c.height = 1080;
        }
        clips.clips[1].width = 1080;  // vertical phone clip
        clips.clips[1].height = 1920;
        youtube.plan_hash = "p1";
        youtube.titles = {"Pantai Contohsari: Liburan Keluarga", "Pantai Contohsari Ramah Anak?",
                          "Main Ombak di Pantai Contohsari"};
        youtube.chapters = {{0, "Pembuka"}, {10, "Main"}, {34, "Pulang"}};
        thumbs.plan_hash = "p1";
        music.cues = {{"isi", "ombak", 0, -18, -10}};
        models::MusicTrack ombak;
        ombak.id = "ombak";
        ombak.file = "ombak.mp3";
        ombak.title = "Ombak";
        ombak.artist = "Artis";
        ombak.source = models::MusicSource::Pixabay;
        ombak.license = "Pixabay License";
        ombak.source_url = "https://pixabay.com/music/ombak";
        ombak.proof_file = "ombak.lisensi.png";
        ombak.credit = "Ombak oleh Artis";
        library.tracks = {ombak};

        in.render = &render;
        in.format = &format;
        in.file = {1920, 1080, 30.0, true, false};
        in.media.integrated_lufs = -14.2;
        in.media.true_peak_db = -1.6;
        in.expected_width = 1920;
        in.expected_height = 1080;
        in.expected_fps = 30.0;
        in.plan = &plan;
        in.clips = &clips;
        in.transcript = &transcript;
        in.srt =
            "1\n00:00:00,500 --> 00:00:02,000\nHalo semuanya, kita di Pantai Contohsari\n\n"
            "2\n00:00:02,000 --> 00:00:04,000\nombaknya besar\n";
        in.youtube = &youtube;
        in.thumbnails = &thumbs;
        for (int i = 1; i <= 3; ++i) {
            in.thumbnail_facts.push_back({"output/x.thumb-" + std::to_string(i) + ".jpg", "PANTAI CONTOHSARI", true,
                                          1280, 720, 300000, 8.0, 14.0});
        }
        in.music = &music;
        in.library = &library;
        in.places = {"Pantai Contohsari"};
        in.safe_zone = SafeZone{0.05, 0.05, 0.95, 0.88};
    }
};

std::vector<models::Finding> with_level(const std::vector<models::Finding>& all, FindingLevel level) {
    std::vector<models::Finding> out;
    for (const auto& f : all) {
        if (f.level == level) {
            out.push_back(f);
        }
    }
    return out;
}

const models::Finding* find(const std::vector<models::Finding>& all, std::string_view rule, FindingLevel level) {
    for (const auto& f : all) {
        if (f.rule == rule && f.level == level) {
            return &f;
        }
    }
    return nullptr;
}

std::string describe(const std::vector<models::Finding>& all) {
    std::string out;
    for (const auto& f : all) {
        out += f.rule + " " + nlohmann::json(f.level).get<std::string>() + ": " + f.message + "\n";
    }
    return out;
}

}  // namespace

TEST_CASE("quality standard: defaults, user values and per-format overrides", "[quality]") {
    test::TempDir dir;
    auto std = load_quality_standard(dir.path() / "quality.yaml", "panduan_keluarga");
    REQUIRE(std.has_value());
    CHECK(std->audio.target_lufs == -14.0);
    CHECK(std->chapters.min_count == 3);
    CHECK(std->thumbnail.max_bytes == 2097152);
    const QualityThresholds builtin;
    CHECK(std->footage.blur_minor == builtin.blur_minor);  // the YAML and the code agree
    CHECK(std->footage.clipping_major == builtin.clipping_major);
    CHECK(std->footage.dark_mean == builtin.dark_mean);

    test::write_file(dir.path() / "quality.yaml",
                     "footage:\n  blur_minor: 50\naudio:\n  silence_max_s: 3\nformats:\n  shorts:\n"
                     "    rhythm:\n      broll_max_s: 5\n");
    auto mine = load_quality_standard(dir.path() / "quality.yaml", "panduan_keluarga");
    REQUIRE(mine.has_value());
    CHECK(mine->audio.silence_max_s == 3.0);
    CHECK(mine->rhythm.broll_max_s == 8.0);
    CHECK(mine->footage.blur_minor == 50.0);
    auto shorts = load_quality_standard(dir.path() / "quality.yaml", "shorts");
    CHECK(shorts->rhythm.broll_max_s == 5.0);
    CHECK(shorts->audio.silence_max_s == 3.0);

    test::write_file(dir.path() / "quality.yaml", "audio:\n  silence_max_s: -1\n");
    CHECK_FALSE(load_quality_standard(dir.path() / "quality.yaml", "x").has_value());

    auto zones = load_safe_zones(dir.path() / "safe_zones.yaml");
    REQUIRE(zones.has_value());
    CHECK(zones->at("16:9").bottom == 0.88);
    CHECK(zones->at("9:16").right == 0.80);
    test::write_file(dir.path() / "safe_zones.yaml",
                     "zones:\n  \"4:3\": {left: 0.1, top: 0.1, right: 0.9, bottom: 2}\n");
    CHECK_FALSE(load_safe_zones(dir.path() / "safe_zones.yaml").has_value());
}

TEST_CASE("ffmpeg quality log: loudness, black, frozen and silent spans", "[quality]") {
    const std::string log = R"([silencedetect @ 0x1] silence_start: 0
[freezedetect @ 0x2] lavfi.freezedetect.freeze_start: 0
[silencedetect @ 0x1] silence_end: 2.00002 | silence_duration: 2.00002
[blackdetect @ 0x3] black_start:0 black_end:2 black_duration:2
[freezedetect @ 0x2] lavfi.freezedetect.freeze_duration: 2
[freezedetect @ 0x2] lavfi.freezedetect.freeze_end: 2
[freezedetect @ 0x2] lavfi.freezedetect.freeze_start: 8.5
[silencedetect @ 0x1] silence_start: 9
[Parsed_ebur128_2 @ 0x4] Summary:

  Integrated loudness:
    I:         -14.3 LUFS
    Threshold: -24.5 LUFS

  Loudness range:
    LRA:         3.1 LU
    Threshold: -34.4 LUFS
    LRA low:   -15.6 LUFS
    LRA high:  -12.5 LUFS

  True peak:
    Peak:       -1.7 dBFS
)";
    const auto m = parse_quality_log(log, 10.0);
    CHECK(m.integrated_lufs == Approx(-14.3));
    CHECK(m.loudness_range == Approx(3.1));
    CHECK(m.true_peak_db == Approx(-1.7));
    REQUIRE(m.black.size() == 1);
    CHECK(m.black[0].length() == Approx(2.0));
    REQUIRE(m.frozen.size() == 2);
    CHECK(m.frozen[1].start_s == 8.5);
    CHECK(m.frozen[1].end_s == 10.0);  // still frozen at the end
    REQUIRE(m.silent.size() == 2);
    CHECK(m.silent[0].end_s == Approx(2.00002));
    CHECK(m.silent[1].length() == Approx(1.0));

    const auto silent = parse_quality_log("Summary:\n    I:         -inf LUFS\n", 5.0);
    REQUIRE(silent.integrated_lufs.has_value());
    CHECK(std::isinf(*silent.integrated_lufs));
    CHECK_FALSE(parse_quality_log("", 5.0).integrated_lufs.has_value());

    const ToolsConfig tools;
    const QualityStandard standard;
    const auto diff =
        test::golden_mismatch("quality_probe", quality_probe_args(tools, "/work/p/output/p.mp4", standard));
    INFO(diff);
    CHECK(diff.empty());
    const auto mute = quality_probe_args(tools, "/x.mp4", standard, false);
    CHECK(std::ranges::find(mute, "[a]") == mute.end());
}

TEST_CASE("a clean video is green everywhere, features that do not exist yet are 'belum berlaku'", "[quality]") {
    Clean c;
    const auto findings = check_quality(c.in);
    INFO(describe(findings));
    CHECK(with_level(findings, FindingLevel::Red).empty());
    CHECK(with_level(findings, FindingLevel::Yellow).empty());
    CHECK(find(findings, "privasi.blur", FindingLevel::NotApplicable) != nullptr);
    CHECK(find(findings, "hook.logo", FindingLevel::NotApplicable) != nullptr);
    CHECK(find(findings, "akhir.end_screen", FindingLevel::Green) != nullptr);
    CHECK(find(findings, "hak.lisensi_musik", FindingLevel::Green) != nullptr);
    CHECK_THAT(find(findings, "gambar.latar_blur", FindingLevel::Green)->message, ContainsSubstring("1 klip"));
    const auto counts = count_findings(findings);
    CHECK(counts.green > 20);
    CHECK(counts.not_applicable == 3);
}

TEST_CASE("audio rules: loudness, true peak, silence", "[quality]") {
    Clean c;
    c.in.media.integrated_lufs = -15.5;
    c.in.media.true_peak_db = 0.4;
    c.in.media.silent = {{20.0, 22.5}, {40.0, 46.0}};
    auto f = check_quality(c.in);
    CHECK(find(f, "audio.loudness", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "audio.true_peak", FindingLevel::Red) != nullptr);
    const auto* yellow = find(f, "audio.hening", FindingLevel::Yellow);
    REQUIRE(yellow != nullptr);
    CHECK(*yellow->time_s == 20.0);
    CHECK(*yellow->section_id == "isi");
    CHECK_FALSE(yellow->fix.empty());
    REQUIRE(find(f, "audio.hening", FindingLevel::Red) != nullptr);
    CHECK(*find(f, "audio.hening", FindingLevel::Red)->section_id == "penutup");

    c.in.media.integrated_lufs = -25.0;
    c.in.media.true_peak_db = -0.5;
    f = check_quality(c.in);
    CHECK(find(f, "audio.loudness", FindingLevel::Red) != nullptr);
    CHECK(find(f, "audio.true_peak", FindingLevel::Yellow) != nullptr);

    c.in.media.integrated_lufs = -std::numeric_limits<double>::infinity();
    CHECK(find(check_quality(c.in), "audio.loudness", FindingLevel::Yellow) != nullptr);
    c.in.file.has_audio = false;
    CHECK(find(check_quality(c.in), "audio.loudness", FindingLevel::Red) != nullptr);
}

TEST_CASE("image rules: black, frozen, resolution", "[quality]") {
    Clean c;
    c.in.media.black = {{5.0, 5.7}, {30.0, 32.0}};
    c.in.media.frozen = {{12.0, 15.5}, {40.0, 47.0}, {48, 52}, {53, 57}, {58, 60}};
    c.in.file.width = 1280;
    auto f = check_quality(c.in);
    CHECK(find(f, "gambar.hitam", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "gambar.hitam", FindingLevel::Red) != nullptr);
    CHECK(find(f, "gambar.beku", FindingLevel::Red) != nullptr);
    CHECK(find(f, "gambar.resolusi", FindingLevel::Red) != nullptr);
    bool summed = false;
    for (const auto& x : f) {
        summed = summed || (x.rule == "gambar.beku" && x.message.find("dan 1 tempat lain") != std::string::npos);
    }
    CHECK(summed);
}

TEST_CASE("text rules: safe area, lines, duration, end screen; vertical video", "[quality]") {
    Clean c;
    c.render.overlays.push_back({"teks_lokasi", "Bawah sekali", 20.0, 21.0, 115, 1000, 600, 60, 3});
    c.render.overlays.push_back({"teks_lokasi", "Di akhir", 50.0, 54.0, 115, 870, 600, 60, 1});
    auto f = check_quality(c.in);
    CHECK(find(f, "teks.area_aman", FindingLevel::Red) != nullptr);
    CHECK(find(f, "teks.baris", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "teks.durasi", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "teks.end_screen", FindingLevel::Yellow) != nullptr);

    c.in.safe_zone.reset();
    CHECK(find(check_quality(c.in), "teks.area_aman", FindingLevel::NotApplicable) != nullptr);
    c.render.overlays.clear();
    CHECK(find(check_quality(c.in), "teks.area_aman", FindingLevel::Green) != nullptr);

    // The renderer puts location text inside the vertical safe area too.
    RenderSettings vertical;
    vertical.width = 1080;
    vertical.height = 1920;
    const SafeZone shorts{0.06, 0.15, 0.80, 0.68};
    CHECK(overlay_margin_x(vertical) >= shorts.left * 1080);
    CHECK(overlay_bottom_y(vertical) <= shorts.bottom * 1920);
}

TEST_CASE("subtitle rules and the srt reader", "[quality]") {
    const auto cues = parse_srt(
        "1\r\n00:00:01,000 --> 00:00:02,500\r\nsatu\r\ndua\r\n\r\nrusak\n"
        "00:00:0x --> 00:00:03,000\nx\n\n3\n01:00:03.250 --> 01:00:04,000\ntiga\n");
    REQUIRE(cues.size() == 2);
    CHECK(cues[0].text == "satu\ndua");
    CHECK(cues[0].end_s == 2.5);
    CHECK(cues[1].start_s == Approx(3603.25));

    Clean c;
    c.in.srt = "1\n00:00:01,000 --> 00:00:03,000\n" + std::string(50, 'a') +
               "\nbaris dua\nbaris tiga\n\n2\n00:00:02,500 --> 00:00:04,000\nkita ke pantai contohsari\n\n"
               "3\n00:00:05,000 --> 00:00:06,000\ndi Pantai Contosari hari ini\n";
    auto f = check_quality(c.in);
    CHECK(find(f, "subtitle.panjang", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "subtitle.baris", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "subtitle.tumpang", FindingLevel::Yellow) != nullptr);
    int names = 0;
    for (const auto& x : f) {
        names += x.rule == "subtitle.nama_tempat" && x.level == FindingLevel::Yellow ? 1 : 0;
    }
    CHECK(names == 2);  // wrong capitals and a typo

    c.in.srt.reset();
    CHECK(find(check_quality(c.in), "subtitle.ada", FindingLevel::Yellow) != nullptr);
    CHECK(edit_distance("Contosari", "contohsari") == 1);
    CHECK(edit_distance("", "abc") == 3);
}

TEST_CASE("chapter and title rules", "[quality]") {
    Clean c;
    c.youtube.chapters = {{2, "Pembuka"}, {9, "Main"}};
    auto f = check_quality(c.in);
    CHECK(find(f, "chapter.awal", FindingLevel::Red) != nullptr);
    CHECK(find(f, "chapter.jumlah", FindingLevel::Red) != nullptr);
    CHECK(find(f, "chapter.panjang", FindingLevel::Red) != nullptr);  // 2..9 = 7 s

    c.youtube.chapters = {{0, "A"}, {20, "B"}, {80, "C"}};
    CHECK(find(check_quality(c.in), "chapter.cocok", FindingLevel::Red) != nullptr);
    c.youtube.chapters.clear();
    CHECK(find(check_quality(c.in), "chapter.jumlah", FindingLevel::Yellow) != nullptr);
    c.youtube.plan_hash = "lain";
    CHECK(find(check_quality(c.in), "chapter.cocok", FindingLevel::Red) != nullptr);

    c.youtube.plan_hash = "p1";
    c.youtube.titles = {"Liburan seru bersama keluarga kecil kami di Pantai Contohsari", std::string(75, 'x'),
                        std::string(101, 'y')};
    f = check_quality(c.in);
    CHECK(find(f, "judul.kata_kunci", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "judul.panjang", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "judul.panjang", FindingLevel::Red) != nullptr);
    c.youtube.titles.clear();
    CHECK(find(check_quality(c.in), "judul.ada", FindingLevel::Red) != nullptr);
    c.in.youtube = nullptr;
    CHECK(find(check_quality(c.in), "chapter.ada", FindingLevel::Yellow) != nullptr);
}

TEST_CASE("thumbnail rules", "[quality]") {
    Clean c;
    c.in.thumbnail_facts[0].width = 1920;
    c.in.thumbnail_facts[1].bytes = 3 * 1024 * 1024;
    c.in.thumbnail_facts[1].text = "SATU DUA TIGA EMPAT LIMA";
    c.in.thumbnail_facts[2].contrast = 1.4;
    c.in.thumbnail_facts[2].text_height = 4.0;
    auto f = check_quality(c.in);
    CHECK(find(f, "thumbnail.ukuran", FindingLevel::Red) != nullptr);
    CHECK(find(f, "thumbnail.kata", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "thumbnail.terbaca", FindingLevel::Red) != nullptr);
    CHECK(find(f, "thumbnail.terbaca", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "thumbnail.aturan", FindingLevel::Green) == nullptr);

    c.in.thumbnail_facts = {{"output/x.jpg", "X", false, 0, 0, 0, std::nullopt, std::nullopt}};
    c.thumbs.plan_hash = "lama";
    f = check_quality(c.in);
    CHECK(find(f, "thumbnail.ada", FindingLevel::Red) != nullptr);
    CHECK(find(f, "thumbnail.cocok", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "thumbnail.terbaca", FindingLevel::NotApplicable) != nullptr);
    c.in.thumbnails = nullptr;
    CHECK(find(check_quality(c.in), "thumbnail.ada", FindingLevel::Yellow) != nullptr);
}

TEST_CASE("rights, privacy, end screen, hook and rhythm", "[quality]") {
    Clean c;
    c.library.tracks[0].license.clear();
    c.in.file.has_location = true;
    c.render.end_screen_s = 0.0;
    c.render.sections[0].end_s = 20.0;
    c.plan.sections[1].segments[0].end_s = 12.0;  // s2: rendered 7.5 s, no speech -> fine
    c.render.segments[1].end_s = 21.0;            // now 11.5 s of B-roll
    auto f = check_quality(c.in);
    CHECK(find(f, "hak.lisensi_musik", FindingLevel::Red) != nullptr);  // required since Bank Musik (Fase 11)
    CHECK(find(f, "privasi.gps", FindingLevel::Red) != nullptr);
    CHECK(find(f, "akhir.end_screen", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "hook.durasi", FindingLevel::Yellow) != nullptr);
    CHECK(find(f, "ritme.broll", FindingLevel::Yellow) != nullptr);

    c.render.segments[1].end_s = 40.0;  // 30.5 s without speech
    CHECK(find(check_quality(c.in), "ritme.broll", FindingLevel::Red) != nullptr);

    c.render.sections.back().start_s = 50.0;  // only 10 s left for the end screen
    CHECK(find(check_quality(c.in), "akhir.end_screen", FindingLevel::Red) != nullptr);
    c.format.end_screen_s = 0.0;
    CHECK(find(check_quality(c.in), "akhir.end_screen", FindingLevel::NotApplicable) != nullptr);
    c.music.cues.clear();
    CHECK(find(check_quality(c.in), "hak.lisensi_musik", FindingLevel::Green) != nullptr);
    c.in.plan = nullptr;
    CHECK(find(check_quality(c.in), "ritme.broll", FindingLevel::NotApplicable) != nullptr);
    c.render.sections.clear();
    CHECK(find(check_quality(c.in), "hook.durasi", FindingLevel::Red) != nullptr);
}

TEST_CASE("brand rules: logo after the hook, thumbnails with channel font and logo", "[quality][brand]") {
    Clean c;
    c.in.brand_logo = true;
    auto f = check_quality(c.in);
    CHECK(find(f, "hook.logo", FindingLevel::Yellow) != nullptr);  // logo in brand/ but not in the video

    // The logo starts with the second section (crossfade: 0.5 s before the hook ends).
    c.render.overlays.push_back({"logo", "logo.png", 9.5, 12.0, 1610, 43, 268, 120, 1});
    f = check_quality(c.in);
    INFO(describe(f));
    CHECK(find(f, "hook.logo", FindingLevel::Green) != nullptr);
    // The logo is not text: the text rules do not count it.
    CHECK_THAT(find(f, "teks.area_aman", FindingLevel::Green)->message, ContainsSubstring("1 teks"));
    CHECK(find(f, "teks.durasi", FindingLevel::Yellow) == nullptr);

    c.render.overlays.back() = {"logo", "intro.mov", 2.0, 6.0, 0, 0, 1920, 1080, 1};
    f = check_quality(c.in);
    CHECK(with_level(f, FindingLevel::Yellow).size() == 2);  // too long and inside the hook

    CHECK(find(f, "thumbnail.gaya", FindingLevel::NotApplicable) != nullptr);
    c.thumbs.brand = models::BrandUse{"", false};
    f = check_quality(c.in);
    CHECK(find(f, "thumbnail.gaya", FindingLevel::Yellow) != nullptr);
    c.thumbs.brand = models::BrandUse{"Nunito/Nunito-Black.ttf", true};
    CHECK(find(check_quality(c.in), "thumbnail.gaya", FindingLevel::Green) != nullptr);
}

TEST_CASE("the report as text", "[quality]") {
    models::QualityReport r;
    r.render_path = "output/trip.uji.mp4";
    r.findings = {{"audio.loudness", FindingLevel::Green, "Loudness -14.0 LUFS.", std::nullopt, std::nullopt, ""},
                  {"audio.hening", FindingLevel::Red, "Hening 6.0 detik.", 40.0, std::string("isi"), "Potong."},
                  {"privasi.blur", FindingLevel::NotApplicable, "Mulai Fase 7C.", std::nullopt, std::nullopt, ""}};
    const auto text = quality_report_text(r, false);
    CHECK_THAT(text, ContainsSubstring("Audio\n  ✖ Hening 6.0 detik. [0:40, isi]\n      → Potong.\n  ✔ Loudness"));
    CHECK_THAT(text, ContainsSubstring("Hak & privasi\n  – Mulai Fase 7C."));
    CHECK_THAT(text, ContainsSubstring("1 hijau, 0 kuning, 1 merah, 1 belum berlaku"));
    CHECK_THAT(text, ContainsSubstring("Perbaiki semua yang merah"));
    CHECK_THAT(quality_report_text(r, true), ContainsSubstring("\033[31m✖\033[0m"));
    r.findings.erase(r.findings.begin() + 1);
    CHECK_THAT(quality_report_text(r, false), ContainsSubstring("travelcut status <proyek> siap_upload"));
    r.preview = true;
    CHECK_THAT(quality_report_text(r, false), ContainsSubstring("versi preview"));
}

TEST_CASE("thumbnail readability at phone size", "[quality][thumbnail]") {
    cv::Mat image(720, 1280, CV_8UC3, cv::Scalar(40, 120, 60));
    cv::Mat base = image.clone();
    cv::putText(image, "PANTAI", {80, 600}, cv::FONT_HERSHEY_DUPLEX, 6.0, cv::Scalar(255, 255, 255), 20);
    const auto box = changed_box(base, image);
    REQUIRE(box.has_value());
    CHECK(box->x < 100);
    CHECK(box->y + box->height > 590);
    CHECK(box->y > 400);
    const auto good = measure_readability(image, *box, 168, 1);
    CHECK(good.contrast > 3.0);
    CHECK(good.text_height == Approx(box->height * 168.0 / 1280.0));

    cv::Mat pale(720, 1280, CV_8UC3, cv::Scalar(235, 235, 235));
    cv::Mat pale_base = pale.clone();
    cv::putText(pale, "PANTAI", {80, 600}, cv::FONT_HERSHEY_DUPLEX, 6.0, cv::Scalar(200, 200, 200), 20);
    const auto pale_box = changed_box(pale_base, pale);
    CHECK_FALSE(pale_box.has_value());  // too faint to even count as a change
    const auto poor = measure_readability(pale, {80, 420, 900, 200}, 168, 1);
    CHECK(poor.contrast < 1.8);

    // The accent bar is ignored; nothing changed means no box; sizes must match.
    cv::Mat bar = base.clone();
    cv::rectangle(bar, {0, 702}, {1280, 720}, cv::Scalar(0, 200, 255), cv::FILLED);
    CHECK_FALSE(changed_box(base, bar, 696).has_value());
    CHECK(changed_box(base, bar).has_value());
    CHECK_FALSE(changed_box(base, cv::Mat(10, 10, CV_8UC3)).has_value());
    CHECK(measure_readability(cv::Mat(), *box, 168, 1).contrast == 1.0);
    CHECK(measure_readability(base, *box, 168, 1).contrast == 1.0);  // one flat colour
}

TEST_CASE("PNG size from the file header", "[quality]") {
    test::TempDir dir;
    // A real 3x2 PNG header (signature + IHDR).
    const std::string png("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\0\x03\0\0\0\x02\x08\x06\0\0\0", 29);
    test::write_file(dir.path() / "a.png", png);
    const auto size = png_size(dir.path() / "a.png");
    REQUIRE(size.has_value());
    CHECK(size->first == 3);
    CHECK(size->second == 2);
    test::write_file(dir.path() / "b.png", "bukan png sama sekali, cukup panjang");
    CHECK_FALSE(png_size(dir.path() / "b.png").has_value());
    CHECK_FALSE(png_size(dir.path() / "tidak-ada.png").has_value());
}

TEST_CASE("end-screen background in the final render graph", "[render][golden]") {
    const ToolsConfig tools;
    auto settings = render_settings("16:9", false, VideoEncoder::X264, models::Theme::Beach);
    FinalInputs in;
    in.sections = {"s1.mkv", "s2.mkv"};
    in.section_lengths = {10.0, 25.0};
    in.transition_s = 0.5;
    in.end_screen_s = 20.0;
    CHECK(final_length(in) == 34.5);
    auto diff = test::golden_mismatch("final_end_screen_blur", final_args(tools, in, settings, "/t/timeline.mkv"));
    INFO(diff);
    CHECK(diff.empty());
    in.end_screen_image = "/data/brand/end_screen.png";
    diff = test::golden_mismatch("final_end_screen_image", final_args(tools, in, settings, "/t/timeline.mkv"));
    INFO(diff);
    CHECK(diff.empty());
    in.end_screen_s = 40.0;  // longer than the video: no end screen
    CHECK(final_filter(in, settings).find("fade=t=in") == std::string::npos);
}
