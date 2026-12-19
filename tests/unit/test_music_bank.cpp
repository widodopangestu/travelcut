#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <future>
#include <mutex>
#include <numbers>
#include <thread>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/MusicBank.hpp"
#include "app/MusicJobs.hpp"
#include "core/AudioAnalysis.hpp"
#include "core/Document.hpp"
#include "core/MusicCatalog.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = kAnalysisSampleRate;
constexpr double kPi = std::numbers::pi;

std::vector<float> clicks(double bpm, double seconds, double lead_silence = 0.0) {
    std::vector<float> s(static_cast<std::size_t>(seconds * kRate), 0.0F);
    const double beat = 60.0 / bpm;
    for (std::size_t i = static_cast<std::size_t>(lead_silence * kRate); i < s.size(); ++i) {
        const double t = static_cast<double>(i) / kRate - lead_silence;
        const double since = std::fmod(t, beat);
        s[i] = static_cast<float>(0.8 * std::sin(2 * kPi * 880 * t) * std::exp(-40 * since) +
                                  0.1 * std::sin(2 * kPi * 220 * t));
    }
    return s;
}

std::vector<float> tone(double hz, double seconds, double amplitude) {
    std::vector<float> s(static_cast<std::size_t>(seconds * kRate));
    for (std::size_t i = 0; i < s.size(); ++i) {
        s[i] = static_cast<float>(amplitude * std::sin(2 * kPi * hz * static_cast<double>(i) / kRate));
    }
    return s;
}

// A sung-like line: harmonic voice with vibrato, opened and closed at syllable speed (4.5 Hz).
std::vector<float> singing(double seconds) {
    std::vector<float> s(static_cast<std::size_t>(seconds * kRate));
    double phase = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        const double f0 =
            200.0 * (1.0 + 0.03 * std::sin(2 * kPi * 5.0 * t)) * (1.0 + 0.1 * std::sin(2 * kPi * 0.3 * t));
        phase += 2 * kPi * f0 / kRate;
        double v = 0.0;
        for (int k = 1; k <= 12; ++k) {
            v += std::sin(k * phase) / k;
        }
        const double syllable = std::pow(std::max(0.0, std::sin(2 * kPi * 4.5 * t)), 2.0);
        s[i] = static_cast<float>(0.25 * v * syllable);
    }
    return s;
}

// Syllables of uneven length (0.12-0.34 s) with short gaps, like real singing or talking.
std::vector<float> uneven_singing(double seconds) {
    std::vector<float> s(static_cast<std::size_t>(seconds * kRate), 0.0F);
    const std::array lengths = {0.22, 0.14, 0.31, 0.18, 0.26, 0.12, 0.34, 0.2};
    double t0 = 0.0;
    double phase = 0.0;
    for (std::size_t n = 0; t0 < seconds; ++n) {
        const double len = lengths[n % lengths.size()];
        const double f0 = 220.0 + 40.0 * static_cast<double>(n % 5);
        for (auto i = static_cast<std::size_t>(t0 * kRate);
             i < std::min(s.size(), static_cast<std::size_t>((t0 + len) * kRate)); ++i) {
            const double u = (static_cast<double>(i) / kRate - t0) / len;  // 0..1 within the syllable
            phase += 2 * kPi * f0 * (1.0 + 0.02 * std::sin(2 * kPi * 5.5 * static_cast<double>(i) / kRate)) / kRate;
            double v = 0.0;
            for (int k = 1; k <= 10; ++k) {
                v += std::sin(k * phase) / k;
            }
            s[i] = static_cast<float>(0.25 * v * std::sin(kPi * u));
        }
        t0 += len + 0.06;
    }
    return s;
}

// A plucked melody: four notes a second that decay at once (guitar, marimba).
std::vector<float> plucks(double seconds) {
    std::vector<float> s(static_cast<std::size_t>(seconds * kRate));
    const std::array notes = {440.0, 523.0, 659.0, 587.0, 494.0};
    for (std::size_t i = 0; i < s.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        const auto n = static_cast<std::size_t>(t * 4.0);
        const double since = t - static_cast<double>(n) / 4.0;
        const double f = notes[n % notes.size()];
        s[i] = static_cast<float>(0.5 * std::exp(-12.0 * since) *
                                  (std::sin(2 * kPi * f * t) + 0.5 * std::sin(4 * kPi * f * t)));
    }
    return s;
}

AudioFeatures analyse(const std::vector<float>& samples) {
    AudioAnalyzer a;
    // Odd chunk sizes: frames must be assembled across chunk borders.
    for (std::size_t i = 0; i < samples.size(); i += 1000) {
        a.feed(std::span<const float>(samples).subspan(i, std::min<std::size_t>(1000, samples.size() - i)));
    }
    return a.finish();
}

std::string raw(const std::vector<float>& samples) {
    std::string out(samples.size() * sizeof(float), '\0');
    std::memcpy(out.data(), samples.data(), out.size());
    return out;
}

Config music_config() {
    Config c;
    c.music.min_tracks_per_mood = 2;
    c.music.moods = {{"pantai_ceria", "Pantai ceria", 100, 130, "ukulele; cerah", {"happy ukulele"}},
                     {"gunung_tenang", "Gunung tenang", 60, 90, "piano; tenang", {"calm piano"}},
                     {"energik", "Energik", 115, 150, "drum; cepat", {}}};
    c.music.story_parts = {{"pembuka", "Pembuka", {"hook"}}, {"penutup", "Penutup", {"rekap", "penutup"}}};
    return c;
}

models::MusicTrack licensed(const std::string& id, std::vector<std::string> moods) {
    models::MusicTrack t;
    t.id = id;
    t.file = id + ".mp3";
    t.title = id;
    t.moods = std::move(moods);
    t.source = models::MusicSource::YoutubeAudioLibrary;
    t.license = "YouTube Audio Library";
    t.source_url = "https://studio.youtube.com/audio";
    t.proof_file = id + ".lisensi.png";
    t.credit = "Musik: " + id;
    return t;
}

struct Bank {
    test::TempDir dir;
    Paths paths{dir.path() / "data"};
    Config config = music_config();

    Bank() {
        fs::create_directories(paths.music_library_dir());
        fs::create_directories(paths.music_dir() / "inbox");
    }
    void put(const models::MusicTrack& t, bool with_files = true) {
        auto lib = load_music_library(paths);
        REQUIRE(lib);
        lib->tracks.push_back(t);
        REQUIRE(save_document(paths.music_library_file(), *lib));
        if (with_files) {
            test::write_file(paths.music_library_dir() / t.file, "audio");
            test::write_file(paths.music_library_dir() / t.proof_file, "bukti");
        }
    }
    void inbox(const std::string& name, const std::string& bytes = "audio", bool old = true) {
        const auto file = paths.music_dir() / "inbox" / name;
        test::write_file(file, bytes);
        if (old) {
            fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::minutes(1));
        }
    }
};

// ffprobe, the decoding pass and loudnorm for songs whose file content names the signal.
void fake_ffmpeg(test::FakeProcessRunner& p) {
    p.handler = [](const std::vector<std::string>& argv) -> std::optional<Result<ProcessResult>> {
        std::string input;
        for (std::size_t i = 0; i + 1 < argv.size(); ++i) {
            if (argv[i] == "-i") {
                input = argv[i + 1];
            }
        }
        if (input.empty() && argv.size() > 1) {
            input = argv.back();
        }
        const auto content = test::read_file(input);
        if (argv.front() == "ffprobe") {
            if (content == "rusak") {
                return ProcessResult{1, "", "Invalid data found"};
            }
            if (content == "video") {
                return ProcessResult{0, R"({"streams":[{"codec_type":"video"}],"format":{"duration":"4.0"}})", ""};
            }
            const std::string title =
                content == "lagu-berjudul" ? R"(,"tags":{"TITLE":"Ombak Pagi","artist":"Contoh"})" : "";
            return ProcessResult{0, R"({"streams":[{"codec_type":"audio"}],"format":{"duration":"12.0")" + title + "}}",
                                 ""};
        }
        const bool loudnorm = std::ranges::any_of(argv, [](const auto& a) { return a.starts_with("loudnorm"); });
        if (loudnorm) {
            return ProcessResult{
                0, "",
                "{\n\"input_i\" : \"-15.24\",\n\"input_tp\" : \"-1.04\",\n\"input_lra\" : \"4.00\",\n"
                "\"input_thresh\" : \"-25.5\",\n\"output_i\" : \"-14.00\",\n\"output_tp\" : \"-1.00\",\n"
                "\"output_lra\" : \"3.00\",\n\"output_thresh\" : \"-24.0\",\n\"normalization_type\" : "
                "\"dynamic\",\n\"target_offset\" : \"0.0\"\n}"};
        }
        return ProcessResult{0, raw(content == "pelan" ? tone(220, 12, 0.05) : clicks(120, 12)), ""};
    };
}

struct FakeTagger final : ILlmProvider {
    std::deque<json> answers;
    std::vector<LlmRequest> requests;
    bool offline{false};
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        requests.push_back(request);
        if (offline) {
            return make_error(ErrorCode::Network, "Ollama tidak bisa dihubungi.");
        }
        REQUIRE_FALSE(answers.empty());
        auto a = answers.front();
        if (answers.size() > 1) {
            answers.pop_front();
        }
        return LlmResponse{a, {"ollama", "palsu", request.prompt, request.prompt_version}};
    }
};

LlmProviderFactory factory_of(FakeTagger& tagger) {
    return [&tagger](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
        struct Ref final : ILlmProvider {
            explicit Ref(FakeTagger& t) : t_(t) {}
            [[nodiscard]] std::string id() const override { return t_.id(); }
            [[nodiscard]] bool supports_images() const override { return false; }
            Result<LlmResponse> complete_json(const LlmRequest& r, std::stop_token s) override {
                return t_.complete_json(r, std::move(s));
            }
            FakeTagger& t_;
        };
        return std::make_unique<Ref>(tagger);
    };
}

}  // namespace

// ------------------------------------------------------------------ audio analysis

TEST_CASE("tempo of synthetic click tracks", "[music][audio]") {
    for (const double bpm : {90.0, 120.0, 140.0}) {
        const auto f = analyse(clicks(bpm, 20));
        INFO(bpm);
        REQUIRE(f.bpm.has_value());
        CHECK(*f.bpm == Approx(bpm).margin(2.0));
        CHECK(f.bpm_confidence > 0.5);
    }
    const auto steady = analyse(tone(261, 15, 0.2));
    CHECK_FALSE(steady.bpm.has_value());  // no beat
    CHECK(steady.duration_s == Approx(15.0).margin(0.01));
    CHECK(estimate_tempo(std::vector<double>(10, 1.0), 100.0).second == 0.0);  // too short
}

TEST_CASE("levels, silence, start and end points and the waveform", "[music][audio]") {
    auto s = clicks(120, 12, 2.0);         // 2 s silence first
    s.resize(s.size() + 3 * kRate, 0.0F);  // 3 s silence at the end
    const auto f = analyse(s);
    CHECK(f.start_s == Approx(2.0).margin(0.05));
    CHECK(f.end_s == Approx(12.0).margin(0.3));
    REQUIRE(f.waveform.size() == static_cast<std::size_t>(kWaveformPoints));
    CHECK(f.waveform.front() == 0.0);
    CHECK(*std::ranges::max_element(f.waveform) == 1.0);

    const auto loud = analyse(tone(261, 10, 0.8));
    const auto quiet = analyse(tone(261, 10, 0.02));
    CHECK(loud.energy > quiet.energy + 0.4);
    CHECK(loud.energy_variation < 0.05);
    auto build = tone(261, 5, 0.1);
    const auto high = tone(261, 5, 0.8);
    build.insert(build.end(), high.begin(), high.end());
    CHECK(analyse(build).energy_variation > 0.5);

    const auto silent = analyse(std::vector<float>(kRate * 3, 0.0F));
    CHECK(silent.energy == 0.0);
    CHECK(silent.end_s == Approx(3.0));
    const auto tiny = analyse(std::vector<float>(100, 0.1F));  // shorter than one frame
    CHECK(tiny.duration_s == Approx(100.0 / kRate));
    CHECK(AudioAnalyzer().finish().duration_s == 0.0);
}

TEST_CASE("a rough guess of singing", "[music][audio]") {
    const auto voice = analyse(singing(20));
    const auto pad = analyse(tone(261, 20, 0.2));
    const auto beat = analyse(clicks(120, 20));
    const auto uneven = analyse(uneven_singing(20));
    const auto melody = analyse(plucks(20));
    INFO("voice " << voice.vocal_score << " uneven " << uneven.vocal_score << " pad " << pad.vocal_score << " beat "
                  << beat.vocal_score << " plucks " << melody.vocal_score);
    CHECK(voice.vocal_score >= 0.5);
    CHECK(uneven.vocal_score >= 0.5);
    CHECK(pad.vocal_score < 0.2);
    CHECK(beat.vocal_score < 0.2);
    CHECK(melody.vocal_score < 0.2);
}

// ------------------------------------------------------------------ catalog rules

TEST_CASE("licenses: required fields and NC/ND warnings", "[music]") {
    Bank b;
    auto t = licensed("ombak", {"pantai_ceria"});
    CHECK(check_license(b.paths, t).missing == std::vector<std::string>{"file bukti"});  // no proof on disk yet
    test::write_file(b.paths.music_library_dir() / t.proof_file, "png");
    CHECK(check_license(b.paths, t).complete());
    CHECK_FALSE(track_usable(b.paths, t));  // the song file itself is missing
    test::write_file(b.paths.music_library_dir() / t.file, "mp3");
    CHECK(track_usable(b.paths, t));

    models::MusicTrack empty;
    CHECK(check_license(b.paths, empty).missing ==
          std::vector<std::string>{"sumber", "jenis lisensi", "URL halaman sumber", "file bukti", "teks kredit"});
    empty.source = models::MusicSource::Other;
    empty.source_url = "studio.youtube.com";  // no scheme
    const auto other = check_license(b.paths, empty);
    CHECK(other.missing.front() == "sumber");  // "lainnya" needs the site name
    CHECK(std::ranges::find(other.missing, "URL halaman sumber") != other.missing.end());

    CHECK(license_warnings("CC BY 4.0").empty());
    CHECK(license_warnings("CC BY-SA 3.0").empty());
    CHECK(license_warnings("YouTube Audio Library").empty());
    CHECK(license_warnings("CC BY-NC 4.0").size() == 1);
    CHECK_THAT(license_warnings("cc by-nc-nd")[0], ContainsSubstring("NonCommercial"));
    CHECK_THAT(license_warnings("cc by-nc-nd")[1], ContainsSubstring("NoDerivatives"));
    CHECK(license_warnings("Attribution-NonCommercial 4.0").size() == 1);
    CHECK(license_warnings("Attribution-NoDerivatives").size() == 1);
    CHECK(license_warnings("Creative Commons Non-Commercial").size() == 1);
    CHECK(license_warnings("NCS").empty());  // the source "NoCopyrightSounds", not a license term
}

TEST_CASE("sources, ids, tags from measurements and story parts", "[music]") {
    CHECK(source_from_text("YouTube Audio Library").first == models::MusicSource::YoutubeAudioLibrary);
    CHECK(source_from_text("NoCopyrightSounds").first == models::MusicSource::Ncs);
    CHECK(source_from_text("ncs").first == models::MusicSource::Ncs);
    CHECK(source_from_text("Pixabay Music").first == models::MusicSource::Pixabay);
    CHECK(source_from_text("Free Music Archive").first == models::MusicSource::Fma);
    CHECK(source_from_text("FMA").first == models::MusicSource::Fma);
    CHECK(source_from_text("incompetech.com").first == models::MusicSource::Incompetech);
    CHECK(source_from_text("Bensound") == std::pair{models::MusicSource::Other, std::string("Bensound")});
    CHECK(source_from_text("").first == models::MusicSource::None);
    models::MusicTrack t;
    t.source = models::MusicSource::Other;
    t.source_name = "Bensound";
    CHECK(source_label(t) == "Bensound");
    t.source_name.clear();
    CHECK(source_label(t) == "Lainnya");
    CHECK(source_label(models::MusicSource::Fma) == "Free Music Archive");
    CHECK(source_label(models::MusicSource::None).empty());

    models::MusicLibrary lib;
    CHECK(make_track_id(lib, "Ombak Pagi (Versi 2)!") == "ombak-pagi-versi-2");
    CHECK(make_track_id(lib, "Lagu Ceria — Énergie") == "lagu-ceria-nergie");
    CHECK(make_track_id(lib, "***") == "lagu");
    lib.tracks.push_back(licensed("ombak-pagi", {}));
    lib.tracks.push_back(licensed("ombak-pagi-2", {}));
    CHECK(make_track_id(lib, "Ombak pagi") == "ombak-pagi-3");
    CHECK(make_track_id(lib, std::string(100, 'a')).size() == 60);

    const auto config = music_config();
    AudioFeatures fast;
    fast.bpm = 128;
    fast.energy = 0.8;
    CHECK(rule_tags(fast, config.music).moods == std::vector<std::string>{"energik", "pantai_ceria"});
    CHECK(rule_tags(fast, config.music).story_parts == std::vector<std::string>{"pembuka"});
    AudioFeatures calm;
    calm.energy = 0.2;
    calm.vocal_score = 0.6;
    const auto tags = rule_tags(calm, config.music);
    CHECK(tags.moods == std::vector<std::string>{"gunung_tenang"});
    CHECK(tags.story_parts == std::vector<std::string>{"penutup"});
    CHECK_THAT(tags.reason, ContainsSubstring("tidak tetap"));
    CHECK_THAT(tags.reason, ContainsSubstring("vokal"));
    AudioFeatures middle;
    middle.energy = 0.5;
    middle.bpm = 100;
    Config tiny;
    tiny.music.moods = {{"lain", "Lain", 0, 0, "", {}}};
    CHECK(rule_tags(middle, tiny.music).moods == std::vector<std::string>{"lain"});  // nothing fits: the first mood
    AudioFeatures epic;
    epic.energy = 0.7;
    epic.energy_variation = 0.6;
    CHECK(rule_tags(epic, tiny.music).moods == std::vector<std::string>{"lain"});

    CHECK(story_part_of(config.music, "hook") == "pembuka");
    CHECK(story_part_of(config.music, "penutup") == "penutup");
    CHECK(story_part_of(config.music, "kuliner").empty());

    models::MusicTrack measured;
    measured.bpm = 90.0;
    measured.analysis = models::MusicAnalysis{};
    measured.analysis->energy = 0.4;
    measured.vocal = true;
    const auto f = features_of(measured);
    CHECK(*f.bpm == 90.0);
    CHECK(f.vocal_score == 1.0);
}

TEST_CASE("version 1 libraries are migrated with a backup", "[music][migration]") {
    Bank b;
    test::write_file(b.paths.music_library_file(), R"({"schema_version":1,"tracks":[
        {"id":"a","file":"a.mp3","moods":["santai"],"source":"YouTube Audio Library","license":"x","credit":"y"},
        {"id":"b","file":"b.mp3","moods":[],"source":"Bensound"},
        {"id":"c","file":"c.mp3","moods":[]}]})");
    auto lib = load_music_library(b.paths);
    REQUIRE(lib);
    CHECK(lib->tracks[0].source == models::MusicSource::YoutubeAudioLibrary);
    CHECK(lib->tracks[1].source == models::MusicSource::Other);
    CHECK(lib->tracks[1].source_name == "Bensound");
    CHECK(lib->tracks[2].source == models::MusicSource::None);
    CHECK(fs::exists(b.paths.music_dir() / "music_library.json.v1.bak"));
    CHECK(json::parse(test::read_file(b.paths.music_library_file()))["schema_version"] == 2);
    json odd = {{"schema_version", 1}};
    CHECK(migrate_music_library_v1(odd));

    test::write_file(b.paths.music_library_file(), "{rusak");
    CHECK_THAT(load_music_library(b.paths).error().message, ContainsSubstring("music_library.json tidak valid"));
}

TEST_CASE("stock per mood, usage and search suggestions without AI", "[music]") {
    Bank b;
    b.put(licensed("a", {"pantai_ceria", "energik"}));
    b.put(licensed("b", {"pantai_ceria"}));
    auto unfinished = licensed("c", {"gunung_tenang"});
    unfinished.credit.clear();
    b.put(unfinished);
    auto odd = licensed("d", {"tidak_ada"});
    b.put(odd);
    models::MusicHistory history;
    for (const char* p : {"p1", "p2", "p3"}) {
        history.uses.push_back({p, "panduan_keluarga", "a", std::string("2026-0") + p[1] + "-01T00:00:00Z"});
    }
    history.uses.push_back({"p1", "shorts", "b", "2026-01-02T00:00:00Z"});
    const auto stock = music_stock(b.paths, *load_music_library(b.paths), history, b.config.music);
    CHECK(stock.usable == 3);
    CHECK(stock.incomplete == 1);
    CHECK(stock.untagged == std::vector<std::string>{"d"});
    REQUIRE(stock.moods.size() == 3);
    CHECK(stock.moods[0].usable == 2);  // pantai_ceria
    CHECK(stock.moods[0].short_by == 0);
    CHECK(stock.moods[1].usable == 0);  // gunung_tenang: one song, license unfinished
    CHECK(stock.moods[1].incomplete == 1);
    CHECK(stock.moods[1].short_by == 2);
    CHECK(stock.moods[2].short_by == 1);
    CHECK(stock.usage[0].uses == 3);
    CHECK(stock.usage[0].projects == 3);
    CHECK(stock.usage[0].overused);
    CHECK(*stock.usage[0].last_used == "2026-03-01T00:00:00Z");
    CHECK_FALSE(stock.usage[1].overused);

    const auto search = rule_search(stock, b.config.music, "2026-07-01T00:00:00Z");
    REQUIRE(search.items.size() == 2);
    CHECK(search.items[0].mood == "gunung_tenang");  // the shortest first
    CHECK(search.items[0].instruments == std::vector<std::string>{"piano"});
    CHECK(search.items[0].keywords == std::vector<std::string>{"calm piano"});
    CHECK(search.items[1].keywords == std::vector<std::string>{"Energik instrumental"});
    CHECK(search.made_by == models::TagOrigin::Rules);
}

// ------------------------------------------------------------------ import

TEST_CASE("the inbox is imported: analysed, moved, tagged and recorded", "[music][import]") {
    Bank b;
    test::FakeProcessRunner process;
    fake_ffmpeg(process);
    b.inbox("Ombak Pagi.MP3", "lagu-berjudul");
    b.inbox("Ombak Pagi.lisensi.png", "png");
    b.inbox("Gunung.wav", "pelan");
    b.inbox("rusak.mp3", "rusak");
    b.inbox("video.m4a", "video");
    b.inbox("baru.mp3", "sedang disalin", false);
    b.inbox("catatan.docx", "x");
    test::write_file(b.paths.music_library_dir() / "langsung.ogg", "lagu");  // put straight into the library
    fs::last_write_time(b.paths.music_library_dir() / "langsung.ogg",
                        fs::file_time_type::clock::now() - std::chrono::minutes(1));

    const auto files = list_inbox(b.paths);
    CHECK(files.size() == 7);
    CHECK(inbox_ready(b.paths) == 4);

    FakeTagger tagger;
    tagger.answers = {json{{"moods", {"pantai_ceria", "pantai_ceria", "energik"}},
                           {"story_parts", {"pembuka"}},
                           {"reason", "Tempo 120 BPM dan energi tinggi."}}};
    MusicBankDeps deps{process, factory_of(tagger)};
    std::vector<StageProgress> seen;
    auto report = import_music(b.paths, b.config, deps, [&](const StageProgress& p) { seen.push_back(p); }, {});
    REQUIRE(report);
    CHECK(report->added == std::vector<std::string>{"gunung", "ombak-pagi", "langsung"});
    CHECK(report->waiting == std::vector<std::string>{"baru.mp3"});
    REQUIRE(report->failed.size() == 2);
    CHECK_THAT(report->failed[0].reason, ContainsSubstring("tidak bisa dibaca"));
    CHECK_THAT(report->failed[1].reason, ContainsSubstring("tidak berisi audio"));
    CHECK_THAT(report->summary(), ContainsSubstring("3 lagu baru"));
    CHECK_THAT(report->summary(), ContainsSubstring("2 gagal"));
    CHECK_THAT(report->summary(), ContainsSubstring("1 masih disalin"));
    CHECK(seen.back().percent == 100.0);

    const auto inbox = b.paths.music_dir() / "inbox";
    CHECK(fs::exists(inbox / "gagal" / "rusak.mp3"));
    CHECK(fs::exists(inbox / "baru.mp3"));
    CHECK(fs::exists(inbox / "catatan.docx"));  // not ours: left alone
    CHECK_FALSE(fs::exists(inbox / "Ombak Pagi.MP3"));
    CHECK(fs::exists(b.paths.music_library_dir() / "ombak-pagi.mp3"));
    CHECK(fs::exists(b.paths.music_library_dir() / "ombak-pagi.lisensi.png"));
    CHECK(fs::exists(b.paths.music_library_dir() / "langsung.ogg"));  // not moved

    auto lib = load_music_library(b.paths);
    REQUIRE(lib);
    REQUIRE(lib->tracks.size() == 3);
    const auto& ombak = *std::ranges::find(lib->tracks, std::string("ombak-pagi"), &models::MusicTrack::id);
    CHECK(ombak.title == "Ombak Pagi");
    CHECK(ombak.artist == "Contoh");
    CHECK(ombak.proof_file == "ombak-pagi.lisensi.png");
    CHECK(ombak.moods == std::vector<std::string>{"pantai_ceria", "energik"});  // duplicate dropped
    CHECK(ombak.moods_by == models::TagOrigin::Ai);
    CHECK(ombak.tagged_by->prompt == "music_tagging");
    CHECK(*ombak.bpm == Approx(120.0).margin(2.0));
    CHECK(*ombak.analysis->loudness_lufs == Approx(-15.2));
    CHECK(ombak.duration_s == 12.0);
    CHECK(ombak.sha256.size() == 64);
    const auto& request = tagger.requests.at(1);  // gunung, then ombak
    CHECK_THAT(request.user, ContainsSubstring("120 BPM"));
    CHECK_THAT(request.user, ContainsSubstring("- pantai_ceria: Pantai ceria"));
    CHECK_THAT(request.user, ContainsSubstring("- penutup: Penutup"));

    // The same song again is a duplicate and leaves the inbox.
    b.inbox("salinan.mp3", "lagu-berjudul");
    auto again = import_music(b.paths, b.config, deps, {}, {});
    REQUIRE(again);
    CHECK(again->duplicates == std::vector<std::string>{"salinan.mp3"});
    CHECK(fs::exists(inbox / "duplikat" / "salinan.mp3"));
    CHECK_THAT(again->summary(), ContainsSubstring("sudah ada"));

    auto settled = import_music(b.paths, b.config, deps, {}, {}, std::chrono::seconds(0));
    REQUIRE(settled);
    CHECK(settled->added == std::vector<std::string>{"baru"});  // done copying now
    auto nothing = import_music(b.paths, b.config, deps, {}, {});
    REQUIRE(nothing);
    CHECK(nothing->summary() == "Tidak ada lagu baru di music/inbox/.");
}

TEST_CASE("tagging falls back to the measurements and retries labels outside the list", "[music][import]") {
    Bank b;
    test::FakeProcessRunner process;
    fake_ffmpeg(process);
    b.inbox("a.mp3", "klik");
    FakeTagger tagger;
    tagger.offline = true;
    MusicBankDeps deps{process, factory_of(tagger)};
    auto report = import_music(b.paths, b.config, deps, {}, {});
    REQUIRE(report);
    CHECK(report->ai_problems.size() == 1);
    auto lib = load_music_library(b.paths);
    CHECK(lib->tracks[0].moods_by == models::TagOrigin::Rules);
    CHECK_FALSE(lib->tracks[0].moods.empty());

    // Retagging asks the AI; a label outside the list is sent back with feedback.
    tagger.offline = false;
    tagger.answers = {json{{"moods", {"disko"}}, {"story_parts", {"pembuka"}}, {"reason", "Tempo cepat sekali."}},
                      json{{"moods", {"energik"}}, {"story_parts", {"penutup"}}, {"reason", "Tempo cepat sekali."}}};
    auto track = retag_track(b.paths, b.config, factory_of(tagger), "a", {});
    REQUIRE(track);
    CHECK(track->moods == std::vector<std::string>{"energik"});
    CHECK(track->moods_by == models::TagOrigin::Ai);
    CHECK_THAT(tagger.requests.back().user, ContainsSubstring("tidak ada di daftar: disko"));

    // Every answer wrong: the rules stay and the AI problem is reported.
    tagger.answers = {json{{"moods", {"disko"}}, {"story_parts", {"pembuka"}}, {"reason", "Tempo cepat sekali."}}};
    auto refused = retag_track(b.paths, b.config, factory_of(tagger), "a", {});
    REQUIRE_FALSE(refused);
    CHECK_THAT(refused.error().message, ContainsSubstring("di luar daftar"));
    tagger.answers = {json{{"bukan", "schema"}}};
    CHECK_FALSE(retag_track(b.paths, b.config, factory_of(tagger), "a", {}));
    CHECK(retag_track(b.paths, b.config, factory_of(tagger), "hilang", {}).error().code == ErrorCode::NotFound);
    const LlmProviderFactory broken = [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
        return make_error(ErrorCode::InvalidArgument, "Tugas music_tagging tidak ada di llm.routing.");
    };
    CHECK_THAT(tag_song(lib->tracks[0], b.config, broken, {}).problem, ContainsSubstring("llm.routing"));
    CHECK(tag_song(lib->tracks[0], b.config, {}, {}).problem == "AI tidak dipakai");

    // Without ffmpeg the import stops at once and keeps the song in the inbox.
    test::FakeProcessRunner none;
    MusicBankDeps no_ffmpeg{none, {}};
    b.inbox("b.mp3", "klik lain");  // other content: not a duplicate of a.mp3
    auto stopped = import_music(b.paths, b.config, no_ffmpeg, {}, {});
    REQUIRE_FALSE(stopped);
    CHECK_THAT(stopped.error().message, ContainsSubstring("ffprobe tidak ditemukan"));
    CHECK(fs::exists(b.paths.music_dir() / "inbox" / "b.mp3"));
    std::stop_source stop;
    stop.request_stop();
    CHECK(import_music(b.paths, b.config, deps, {}, stop.get_token()).error().code == ErrorCode::Cancelled);
}

TEST_CASE("search suggestions from the AI are checked against the short moods", "[music]") {
    Bank b;
    b.put(licensed("a", {"pantai_ceria"}));
    b.put(licensed("a2", {"pantai_ceria"}));  // enough beach songs: only gunung_tenang and energik are short
    FakeTagger tagger;
    const auto item = [](const char* mood) {
        return json{{"mood", mood},
                    {"bpm_min", 90},
                    {"bpm_max", 60},
                    {"instruments", {"piano"}},
                    {"keywords", {"calm piano", "peaceful"}},
                    {"sources", {"youtube_audio_library"}},
                    {"note", "Pilih yang tanpa vokal."}};
    };
    tagger.answers = {json{{"suggestions", {item("pantai_ceria")}}},  // not short enough to need songs
                      json{{"suggestions", {item("gunung_tenang"), item("gunung_tenang")}}}};
    auto list = suggest_songs(b.paths, b.config, factory_of(tagger), {});
    REQUIRE(list);
    CHECK(list->made_by == models::TagOrigin::Ai);
    REQUIRE(list->items.size() == 2);  // gunung_tenang by the AI (once), then the rule-based one it skipped
    CHECK(list->items[0].mood == "gunung_tenang");
    CHECK(list->items[0].bpm_min == 60);  // swapped into order
    CHECK(list->items[1].mood == "energik");
    CHECK(list->items[1].keywords == std::vector<std::string>{"Energik instrumental"});
    CHECK_THAT(tagger.requests.back().user, ContainsSubstring("mood yang tidak kurang: pantai_ceria"));
    CHECK_THAT(tagger.requests.front().user, ContainsSubstring("contoh kata kunci: \"calm piano\""));
    auto saved = load_song_search(b.paths);
    REQUIRE(saved);
    CHECK((*saved)->items.size() == 2);

    tagger.offline = true;
    auto rules = suggest_songs(b.paths, b.config, factory_of(tagger), {});
    REQUIRE(rules);
    CHECK(rules->made_by == models::TagOrigin::Rules);

    b.config.music.min_tracks_per_mood = 0;
    auto none = suggest_songs(b.paths, b.config, factory_of(tagger), {});
    REQUIRE(none);
    CHECK(none->items.empty());
}

// ------------------------------------------------------------------ user edits and files

TEST_CASE("the user corrects moods and fills in the license", "[music]") {
    Bank b;
    auto t = licensed("ombak", {"energik"});
    t.source = models::MusicSource::None;
    t.credit.clear();
    b.put(t);
    auto updated = update_track(b.paths, b.config, "ombak",
                                {{"moods", {"pantai_ceria", "pantai_ceria"}},
                                 {"story_parts", {"penutup"}},
                                 {"vocal", true},
                                 {"source", "lainnya"},
                                 {"source_name", "  Bensound "},
                                 {"license", "CC BY-ND 4.0"},
                                 {"source_url", "https://example.org/ombak"},
                                 {"credit", "Ombak oleh Contoh"},
                                 {"title", "Ombak"},
                                 {"artist", "Contoh"}});
    REQUIRE(updated);
    CHECK(updated->moods == std::vector<std::string>{"pantai_ceria"});
    CHECK(updated->moods_by == models::TagOrigin::User);
    CHECK(*updated->vocal);
    CHECK(updated->source_name == "Bensound");
    CHECK(check_license(b.paths, *updated).complete());
    CHECK(check_license(b.paths, *updated).warnings.size() == 1);
    CHECK_FALSE(update_track(b.paths, b.config, "ombak", {{"vocal", nullptr}})->vocal.has_value());

    const auto refused = [&](const json& change) {
        auto r = update_track(b.paths, b.config, "ombak", change);
        REQUIRE_FALSE(r);
        return r.error().message;
    };
    CHECK_THAT(refused({{"moods", {"disko"}}}), ContainsSubstring("Mood \"disko\" tidak ada di daftar"));
    CHECK_THAT(refused({{"moods", json::array()}}), ContainsSubstring("minimal satu"));
    CHECK_THAT(refused({{"moods", "energik"}}), ContainsSubstring("daftar"));
    CHECK_THAT(refused({{"story_parts", {"tengah"}}}), ContainsSubstring("Bagian cerita"));
    CHECK_THAT(refused({{"source", "spotify"}}), ContainsSubstring("harus salah satu"));
    CHECK_THAT(refused({{"source", 3}}), ContainsSubstring("harus salah satu"));
    CHECK_THAT(refused({{"source_url", "ftp://x"}}), ContainsSubstring("https://"));
    CHECK_THAT(refused({{"title", ""}}), ContainsSubstring("tidak boleh kosong"));
    CHECK_THAT(refused({{"title", 5}}), ContainsSubstring("teks"));
    CHECK_THAT(refused({{"credit", std::string(600, 'x')}}), ContainsSubstring("500"));
    CHECK_THAT(refused({{"vocal", "ya"}}), ContainsSubstring("true, false"));
    CHECK_THAT(refused({{"file", "lain.mp3"}}), ContainsSubstring("tidak bisa diubah"));
    CHECK_THAT(refused(json::object()), ContainsSubstring("Tidak ada perubahan"));
    CHECK(update_track(b.paths, b.config, "hilang", {{"title", "x"}}).error().code == ErrorCode::NotFound);
}

TEST_CASE("proof files and uploads stay inside the music folder", "[music]") {
    Bank b;
    auto t = licensed("ombak", {"energik"});
    b.put(t);
    auto proof = save_proof(b.paths, "ombak", "Tangkapan Layar.PDF", "%PDF");
    REQUIRE(proof);
    CHECK(proof->proof_file == "ombak.lisensi.pdf");
    CHECK_FALSE(fs::exists(b.paths.music_library_dir() / "ombak.lisensi.png"));  // the older proof is replaced
    CHECK(test::read_file(b.paths.music_library_dir() / "ombak.lisensi.pdf") == "%PDF");
    CHECK_THAT(save_proof(b.paths, "ombak", "bukti.exe", "x").error().message, ContainsSubstring("PDF"));
    CHECK_THAT(save_proof(b.paths, "ombak", "../../x.png", "x")->proof_file, ContainsSubstring("ombak.lisensi.png"));
    CHECK(save_proof(b.paths, "ombak", ".tersembunyi.png", "x").error().code == ErrorCode::InvalidArgument);
    CHECK(save_proof(b.paths, "ombak", "a.png", "").error().code == ErrorCode::InvalidArgument);
    CHECK(save_proof(b.paths, "hilang", "a.png", "x").error().code == ErrorCode::NotFound);

    const auto source = b.dir.path() / "unduhan" / "bukti.jpg";
    test::write_file(source, "jpg");
    auto copied = copy_proof(b.paths, "ombak", source);
    REQUIRE(copied);
    CHECK(copied->proof_file == "ombak.lisensi.jpg");
    CHECK(fs::exists(source));  // the user's file stays where it was
    CHECK(copy_proof(b.paths, "ombak", b.dir.path() / "tidak-ada.png").error().code == ErrorCode::NotFound);

    auto first = save_to_inbox(b.paths, "Lagu Baru.mp3", "mp3");
    REQUIRE(first);
    CHECK(*first == "Lagu Baru.mp3");
    CHECK(*save_to_inbox(b.paths, "Lagu Baru.mp3", "mp3") == "Lagu Baru (2).mp3");
    CHECK(*save_to_inbox(b.paths, "C:\\\\x/../bukti.png", "png") == "bukti.png");
    CHECK(inbox_ready(b.paths) == 2);  // uploads are complete files: no waiting
    CHECK(save_to_inbox(b.paths, "virus.exe", "x").error().code == ErrorCode::InvalidArgument);
    CHECK(save_to_inbox(b.paths, "a\x01.mp3", "x").error().code == ErrorCode::InvalidArgument);
    CHECK(save_to_inbox(b.paths, "kosong.mp3", "").error().code == ErrorCode::InvalidArgument);
    CHECK(is_song_file("a.FLAC"));
    CHECK(is_proof_file("a.webp"));
    CHECK_FALSE(is_song_file("a.mp4"));
}

// ------------------------------------------------------------------ the server's worker

TEST_CASE("the music worker runs one task at a time and watches the inbox", "[music][jobs]") {
    std::mutex m;
    std::vector<std::string> ran;
    std::atomic<int> ready{0};
    std::promise<void> release;
    auto gate = release.get_future().share();
    MusicJobs jobs(
        [&](const MusicTask& task, const ProgressCallback& progress, const std::stop_token&) -> Result<std::string> {
            progress({"musik", 50.0, "setengah"});
            if (task.kind == "label") {
                gate.wait();
            }
            {
                const std::scoped_lock lock(m);
                ran.push_back(task.kind + ":" + task.track);
            }
            if (task.kind == "saran") {
                return make_error(ErrorCode::Network, "AI tidak bisa dihubungi.");
            }
            return std::string("selesai ") + task.kind;
        },
        [&] { return ready.exchange(0); }, std::chrono::milliseconds(20));
    jobs.start();
    REQUIRE(jobs.submit({"label", "ombak"}));
    auto busy = jobs.submit({"saran", ""});
    REQUIRE_FALSE(busy);
    CHECK(busy.error().code == ErrorCode::Conflict);
    CHECK(jobs.state().running);
    CHECK(jobs.state().kind == "label");
    release.set_value();
    REQUIRE(jobs.wait_idle(std::chrono::seconds(5)));
    CHECK(jobs.state().last_ok);
    CHECK(jobs.state().last_message == "selesai label");

    REQUIRE(jobs.submit({"saran", ""}));
    REQUIRE(jobs.wait_idle(std::chrono::seconds(5)));
    CHECK_FALSE(jobs.state().last_ok);
    CHECK(jobs.state().last_message == "AI tidak bisa dihubungi.");

    ready = 2;  // songs finished copying into the inbox
    for (int i = 0; i < 200 && jobs.state().last_kind != "impor"; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(jobs.state().last_kind == "impor");
    REQUIRE(jobs.wait_idle(std::chrono::seconds(5)));

    MusicJobs nobody({});
    nobody.start();
    REQUIRE(nobody.submit({"impor", ""}));
    REQUIRE(nobody.wait_idle(std::chrono::seconds(5)));
    CHECK_FALSE(nobody.state().last_ok);
}
