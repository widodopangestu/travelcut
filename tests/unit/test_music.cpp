#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/MusicPicker.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

models::MusicTrack track(const std::string& id, const std::string& mood, double duration,
                         const std::string& license = "CC0") {
    models::MusicTrack t;
    t.id = id;
    t.file = id + ".mp3";
    t.moods = {mood};
    t.duration_s = duration;
    t.license = license;
    return t;
}

MusicRequest request(std::vector<std::pair<std::string, std::string>> sections, std::vector<double> durations) {
    return MusicRequest{"pantai-juli", "panduan_keluarga", std::move(sections), std::move(durations), {}};
}

std::set<std::string> all(const models::MusicLibrary& lib) {
    std::set<std::string> out;
    for (const auto& t : lib.tracks) {
        out.insert(t.id);
    }
    return out;
}

}  // namespace

TEST_CASE("music follows the section mood and prefers songs long enough", "[music]") {
    models::MusicLibrary lib;
    lib.tracks = {track("pendek", "pantai_ceria", 30), track("panjang", "pantai_ceria", 200),
                  track("tenang", "gunung_tenang", 200)};
    const auto choice =
        pick_music(request({{"hook", "pantai_ceria"}, {"spot", "gunung_tenang"}}, {60, 100}), lib, {}, all(lib));
    REQUIRE(choice.plan.cues.size() == 2);
    CHECK(choice.plan.cues[0].track_id == "panjang");
    CHECK(choice.plan.cues[1].track_id == "tenang");
    CHECK(choice.plan.cues[0].volume_db == kDefaultMusicDb);
    CHECK(choice.plan.cues[0].ducking_db == kDefaultDuckingDb);
    CHECK(choice.warnings.empty());
}

TEST_CASE("consecutive sections with the same mood keep the song playing", "[music]") {
    models::MusicLibrary lib;
    lib.tracks = {track("a", "santai", 100), track("b", "santai", 100)};
    const auto choice = pick_music(request({{"hook", "santai"}, {"isi", "santai"}, {"rekap", "santai"}}, {30, 40, 50}),
                                   lib, {}, all(lib));
    REQUIRE(choice.plan.cues.size() == 3);
    CHECK(choice.plan.cues[1].track_id == "a");
    CHECK(choice.plan.cues[1].start_offset_s == 30.0);
    CHECK(choice.plan.cues[2].track_id == "b");  // a has only 30 s left: a new song
    CHECK(choice.plan.cues[2].start_offset_s == 0.0);
}

TEST_CASE("songs used by recent projects are avoided", "[music]") {
    models::MusicLibrary lib;
    lib.tracks = {track("lama", "santai", 100), track("baru", "santai", 100)};
    models::MusicHistory history;
    history.uses = {{"proyek-1", "panduan_keluarga", "lama", "2026-06-01T00:00:00Z"},
                    {"pantai-juli", "panduan_keluarga", "baru", "2026-07-01T00:00:00Z"}};  // this project: ignored
    auto choice = pick_music(request({{"hook", "santai"}}, {30}), lib, history, all(lib));
    CHECK(choice.plan.cues[0].track_id == "baru");

    lib.tracks.pop_back();  // only the recent song is left: used anyway, with a warning
    choice = pick_music(request({{"hook", "santai"}}, {30}), lib, history, all(lib));
    CHECK(choice.plan.cues[0].track_id == "lama");
    REQUIRE(choice.warnings.size() == 1);
    CHECK_THAT(choice.warnings[0], ContainsSubstring("stok lagu kurang"));
}

TEST_CASE("only the five most recent other projects count", "[music]") {
    models::MusicHistory history;
    for (int i = 1; i <= 7; ++i) {
        history.uses.push_back({"p" + std::to_string(i), "f", "t" + std::to_string(i), ""});
    }
    const auto recent = recently_used(history, "p7");
    CHECK(recent == std::set<std::string>{"t2", "t3", "t4", "t5", "t6"});
}

TEST_CASE("missing moods and files give warnings", "[music]") {
    models::MusicLibrary lib;
    lib.tracks = {track("x", "pantai_ceria", 100, ""), track("hilang", "gunung_tenang", 100)};
    // Licenses are checked before picking (MusicStage leaves unlicensed songs out of `available`).
    const auto choice = pick_music(request({{"spot", "gunung_tenang"}}, {60}), lib, {}, {"x"});
    REQUIRE(choice.plan.cues.size() == 1);
    CHECK(choice.plan.cues[0].track_id == "x");
    REQUIRE(choice.warnings.size() == 1);
    CHECK_THAT(choice.warnings[0], ContainsSubstring("mood \"gunung_tenang\""));
    CHECK_THAT(choice.warnings[0], ContainsSubstring("Bank Musik"));

    const auto none = pick_music(request({{"spot", "santai"}}, {60}), lib, {}, {});
    CHECK(none.plan.cues.empty());
    CHECK_THAT(none.warnings.at(0), ContainsSubstring("lisensinya lengkap"));
    const auto empty = pick_music(request({{"spot", "santai"}}, {60}), {}, {}, {});
    CHECK_THAT(empty.warnings.at(0), ContainsSubstring("Belum ada lagu di Bank Musik"));
}

TEST_CASE("history keeps one entry per song and replaces this project's old choice", "[music]") {
    models::MusicHistory history;
    history.uses = {{"pantai-juli", "panduan_keluarga", "lama", "t0"}, {"lain", "panduan_keluarga", "x", "t0"}};
    models::MusicPlan plan;
    plan.format = "panduan_keluarga";
    plan.cues = {{"hook", "a", 0, -18, -10}, {"isi", "a", 30, -18, -10}, {"penutup", "b", 0, -18, -10}};
    record_use(history, plan, "pantai-juli", "t1");
    REQUIRE(history.uses.size() == 3);
    CHECK(history.uses[0].project == "lain");
    CHECK(history.uses[1].track_id == "a");
    CHECK(history.uses[2].track_id == "b");
    CHECK(history.uses[2].used_at == "t1");
}

TEST_CASE("a song tagged for the story part wins a tie and starts after its silence", "[music]") {
    models::MusicLibrary lib;
    auto a = track("a", "santai", 100);
    a.story_parts = {"penutup"};
    auto b = track("b", "santai", 100);
    b.story_parts = {"kuliner"};
    b.analysis = models::MusicAnalysis{};
    b.analysis->start_s = 1.5;
    auto c = track("c", "santai", 100);  // not tagged: fits every part
    lib.tracks = {a, b, c};
    auto req = request({{"kuliner", "santai"}}, {30});
    req.story_parts = {"kuliner"};
    auto choice = pick_music(req, lib, {}, all(lib));
    REQUIRE(choice.plan.cues.size() == 1);
    CHECK(choice.plan.cues[0].track_id == "b");
    CHECK(choice.plan.cues[0].start_offset_s == 1.5);
    req.story_parts = {"penutup"};
    CHECK(pick_music(req, lib, {}, all(lib)).plan.cues[0].track_id == "a");
    req.story_parts = {"puncak"};  // nobody tagged it: the untagged song beats the others
    CHECK(pick_music(req, lib, {}, all(lib)).plan.cues[0].track_id == "c");
}
