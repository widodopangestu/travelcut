#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "core/ShotEvaluation.hpp"
#include "core/ShotListRules.hpp"
#include "core/ShotSync.hpp"
#include "core/ShotTemplate.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using namespace tc::models;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

Brief brief(int days = 3, Theme /*theme*/ = Theme::Beach) {
    Brief b;
    b.destination = "Pantai Contoh Fiktif";
    b.start_date = "2026-07-10";
    b.days = days;
    b.members = {{"Ayah", "Ayah", 38}, {"Kakak", "Kakak", 9}};
    b.activities = {"main pasir", "snorkeling"};
    b.location_notes = "Tiket masuk Rp15.000 per orang. Buka jam 06.00.";
    return b;
}

ShotTemplate beach() {
    const Paths paths("/tmp/tidak-ada-travelcut");
    auto tpl = load_shot_template(paths, "pantai");
    REQUIRE(tpl.has_value());
    return *tpl;
}

const ShotItem& item_of(const ShotList& list, std::string_view id) {
    const auto it = std::ranges::find_if(list.items, [&](const ShotItem& i) { return i.id == id; });
    REQUIRE(it != list.items.end());
    return *it;
}

Clip clip(std::string id, std::string recorded_at, int w = 1920, int h = 1080, int rotation = 0) {
    Clip c;
    c.id = std::move(id);
    c.source_path = "/footage/" + c.id + ".mp4";
    c.recorded_at = std::move(recorded_at);
    c.width = w;
    c.height = h;
    c.rotation = rotation;
    c.duration_s = 60;
    return c;
}

Scene scene(std::string id, std::string clip_id, double start, double end, std::optional<ShotCategory> category,
            double score = 15, std::vector<QualityIssue> issues = {}) {
    Scene s;
    s.id = std::move(id);
    s.clip_id = std::move(clip_id);
    s.start_s = start;
    s.end_s = end;
    s.category = category;
    s.description = "deskripsi " + s.id;
    s.scores = SceneScores{score / 3, score / 3, score / 3};
    s.issues = std::move(issues);
    return s;
}

ShotItem shot(std::string id, int day, ShotCategory category, ShotPriority priority = ShotPriority::Required,
              double min_s = 3, Orientation o = Orientation::Landscape) {
    ShotItem i;
    i.id = std::move(id);
    i.day = day;
    i.category = category;
    i.priority = priority;
    i.min_duration_s = min_s;
    i.orientation = o;
    i.description = "shot " + i.id;
    return i;
}

}  // namespace

TEST_CASE("built-in shot templates load and cover the sub-types", "[shots]") {
    const Paths paths("/tmp/tidak-ada-travelcut");
    CHECK(shot_template_ids(paths) == std::vector<std::string>{"pantai", "pegunungan"});
    auto mountain = load_shot_template(paths, "pegunungan");
    REQUIRE(mountain.has_value());
    for (const auto* s : {"kebun_teh", "curug", "danau", "camping", "bukit_sunrise", "kawah"}) {
        INFO(s);
        REQUIRE(mountain->subtypes.contains(s));
        CHECK_FALSE(mountain->subtypes.at(s).safety.empty());
        CHECK_FALSE(mountain->subtypes.at(s).items.empty());
    }
    const auto tpl = beach();
    for (const auto* s : {"pasir_putih", "tebing", "muara"}) {
        CHECK(tpl.subtypes.contains(s));
    }
    CHECK_FALSE(tpl.tech_tips.empty());
    CHECK_FALSE(tpl.safety.empty());
    CHECK(theme_id(Theme::Mountain) == "pegunungan");

    auto missing = load_shot_template(paths, "lainnya");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == ErrorCode::NotFound);
    CHECK_THAT(missing.error().message, ContainsSubstring("pantai atau pegunungan"));
}

TEST_CASE("a user template replaces the built-in one and is validated", "[shots]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    std::filesystem::create_directories(paths.shot_templates_dir());
    test::write_file(paths.shot_templates_dir() / "kuliner.yaml", R"(schema_version: 1
id: kuliner
theme: lainnya
name: Kuliner
items:
  - {id: makan, day: setiap, story_section: kuliner, category: kuliner, priority: wajib, description: Makan}
  - {id: makan, day: pertama, story_section: kuliner, category: kuliner, priority: bagus, description: Lagi}
)");
    CHECK(shot_template_ids(paths) == std::vector<std::string>{"kuliner", "pantai", "pegunungan"});
    auto dup = load_shot_template(paths, "kuliner");
    REQUIRE_FALSE(dup.has_value());
    CHECK_THAT(dup.error().message, ContainsSubstring("dipakai dua kali"));

    test::write_file(paths.shot_templates_dir() / "kuliner.yaml", "schema_version: 1\nid: kuliner\n");
    auto invalid = load_shot_template(paths, "kuliner");
    REQUIRE_FALSE(invalid.has_value());
    CHECK(invalid.error().code == ErrorCode::Validation);
}

TEST_CASE("sub-types come from the brief or its keywords", "[shots]") {
    const auto tpl = beach();
    auto b = brief();
    CHECK(*select_subtypes(tpl, b) == std::vector<std::string>{"pasir_putih"});  // "snorkeling"
    b.activities = {};
    b.location_notes = "Ada muara dan perahu.";
    CHECK(*select_subtypes(tpl, b) == std::vector<std::string>{"muara"});
    b.subtypes = {"tebing"};
    CHECK(*select_subtypes(tpl, b) == std::vector<std::string>{"tebing"});
    b.subtypes = {"kawah"};
    auto wrong = select_subtypes(tpl, b);
    REQUIRE_FALSE(wrong.has_value());
    CHECK_THAT(wrong.error().message, ContainsSubstring("muara, pasir_putih, tebing"));
}

TEST_CASE("template days follow the trip length", "[shots]") {
    CHECK(template_days("pertama", 3) == std::vector<int>{1});
    CHECK(template_days("terakhir", 3) == std::vector<int>{3});
    CHECK(template_days("setiap", 3) == std::vector<int>{1, 2, 3});
    CHECK(template_days("sekali", 3) == std::vector<int>{2});
    CHECK(template_days("sekali", 2) == std::vector<int>{1});
    CHECK(template_days("setiap", 0) == std::vector<int>{1});
}

TEST_CASE("the template expands into a shot list per day", "[shots]") {
    const auto tpl = beach();
    const auto b = brief(3);
    const auto list = expand_template(tpl, {"pasir_putih"}, b, {"hook", "perjalanan", "spot", "kuliner", "penutup"});
    CHECK(list.template_id == "pantai");
    CHECK(list.subtypes == std::vector<std::string>{"pasir_putih"});
    CHECK(item_of(list, "h1-establishing_pantai").day == 1);
    CHECK(item_of(list, "h3-establishing_pantai").day == 3);
    CHECK(item_of(list, "h2-air_jernih").template_item == "air_jernih");
    CHECK(item_of(list, "h3-kesan_keluarga").priority == ShotPriority::Required);
    // Sorted by day, then by story section.
    CHECK(list.items.front().id == "h1-reaksi_melihat_laut");
    CHECK(std::ranges::is_sorted(list.items, {}, &ShotItem::day));
    CHECK(list.tech_tips.size() == tpl.tech_tips.size() + 1);
    CHECK(list.safety.size() == tpl.safety.size() + 1);
    CHECK(validate_shot_list(list, b, tpl).empty());

    auto casual = b;
    casual.trip_type = TripType::Casual;
    const auto shorts = expand_template(tpl, {}, casual);
    CHECK_FALSE(shorts.items.empty());
    CHECK(shorts.items.size() <= kMaxCasualShots);
    CHECK(std::ranges::all_of(shorts.items, [](const ShotItem& i) { return i.orientation == Orientation::Portrait; }));
    CHECK_FALSE(shorts.warnings.empty());
    CHECK_FALSE(has_errors(validate_shot_list(shorts, casual, tpl)));
}

TEST_CASE("invented location facts are found unless the notes contain them", "[shots]") {
    const std::string notes = "Tiket masuk Rp15.000. Buka jam 06.00.";
    CHECK(invented_facts("Tiket Rp 20.000 per orang", notes) == std::vector<std::string>{"Rp 20.000"});
    CHECK(invented_facts("Tiket Rp15.000 sudah termasuk parkir", notes).empty());
    CHECK(invented_facts("Parkir 5 ribu", notes) == std::vector<std::string>{"5 ribu"});
    CHECK(invented_facts("Loket buka pukul 07.30", notes) == std::vector<std::string>{"pukul 07.30"});
    CHECK(invented_facts("Loket buka jam 06.00", notes).empty());
    CHECK(invented_facts("Rekam sebelum jam 08.00 saat kabut", notes).empty());  // not about opening hours
    CHECK(invented_facts("Curug setinggi 80 meter, 1.200 mdpl, 3 km dari parkir", notes) ==
          std::vector<std::string>{"1.200 mdpl", "3 km"});
}

TEST_CASE("shot list rules", "[shots]") {
    const auto tpl = beach();
    const auto b = brief(2);
    auto list = expand_template(tpl, {}, b);
    REQUIRE(validate_shot_list(list, b, tpl).empty());

    SECTION("a required template item may not disappear") {
        std::erase_if(list.items, [](const ShotItem& i) { return i.id == "h1-reaksi_melihat_laut"; });
        const auto issues = validate_shot_list(list, b, tpl);
        REQUIRE(has_errors(issues));
        CHECK_THAT(describe_issues(issues), ContainsSubstring("reaksi_melihat_laut"));
    }
    SECTION("adapting a required item keeps it") {
        list.items.front().description = "Reaksi kakak melihat laut pertama kali";
        CHECK_FALSE(has_errors(validate_shot_list(list, b, tpl)));
    }
    SECTION("days, durations, ids and facts") {
        list.items[0].day = 5;
        list.items[1].min_duration_s = 0;
        list.items[2].id = list.items[3].id;
        list.items[4].tips = "Harga sewa tikar Rp 25.000";
        const auto text = describe_issues(validate_shot_list(list, b, tpl));
        CHECK_THAT(text, ContainsSubstring("hari ke-5"));
        CHECK_THAT(text, ContainsSubstring("Durasi minimal"));
        CHECK_THAT(text, ContainsSubstring("lebih dari satu kali"));
        CHECK_THAT(text, ContainsSubstring("Rp 25.000"));
    }
    SECTION("too many shots on one day") {
        for (std::size_t i = 0; i < kMaxShotsPerDay; ++i) {
            auto extra = list.items.front();
            extra.id = "extra" + std::to_string(i);
            extra.template_item.reset();
            list.items.push_back(extra);
        }
        CHECK_THAT(describe_issues(validate_shot_list(list, b, tpl)), ContainsSubstring("maksimal 20"));
    }
    SECTION("empty list and empty day") {
        list.items.clear();
        CHECK(has_errors(validate_shot_list(list, b, tpl)));
        auto one = expand_template(tpl, {}, brief(1));
        const auto issues = validate_shot_list(one, b, tpl);  // brief says 2 days
        CHECK_THAT(describe_issues(issues), ContainsSubstring("(peringatan) Hari ke-2 belum punya shot"));
    }
}

TEST_CASE("recording times become trip days in the trip's time zone", "[shots]") {
    auto b = brief(3);
    CHECK(trip_day(std::string("2026-07-10T01:00:00Z"), b) == 1);  // 08:00 WIB
    CHECK(trip_day(std::string("2026-07-10T17:30:00Z"), b) == 2);  // 00:30 WIB on day 2
    CHECK(trip_day(std::string("2026-07-09T10:00:00Z"), b) == 1);  // packing the day before
    CHECK(trip_day(std::string("2026-07-20T10:00:00Z"), b) == 3);  // after the trip
    b.utc_offset_h = 9.0;                                          // WIT
    CHECK(trip_day(std::string("2026-07-10T15:30:00Z"), b) == 2);
    CHECK_FALSE(trip_day(std::nullopt, b).has_value());
    CHECK_FALSE(trip_day(std::string("bukan waktu"), b).has_value());
}

TEST_CASE("ShotClassifier: day, orientation, speech and quality", "[shots]") {
    ClipList clips;
    clips.clips = {clip("a", "2026-07-10T01:00:00Z"), clip("b", "2026-07-11T01:00:00Z", 1920, 1080, 90),
                   clip("c", "2026-07-11T02:00:00Z", 1080, 1920)};
    clips.clips[0].recorded_at_corrected = "2026-07-11T01:00:00Z";  // camera clock corrected
    SceneList scenes;
    scenes.scenes = {scene("s1", "a", 0, 10, ShotCategory::Establishing), scene("s2", "b", 0, 8, std::nullopt),
                     scene("s3", "c", 0, 8, ShotCategory::Reaction, 15,
                           {{IssueType::Shaky, IssueSeverity::Major, 9, ""},
                            {IssueType::Blurry, IssueSeverity::Major, 9, ""},
                            {IssueType::Wind, IssueSeverity::Minor, 1, ""}}),
                     scene("s4", "zzz", 0, 4, ShotCategory::Detail)};
    Transcript t;
    t.clips = {{"b", {{0.0, 6.0, "halo semua", {}}}}};
    const auto shots = classify_shots(clips, scenes, &t, brief());
    REQUIRE(shots.size() == 3);  // scene of an unknown clip skipped
    CHECK(shots[0].day == 2);
    CHECK(shots[0].orientation == Orientation::Landscape);
    CHECK(shots[0].clip_name == "a.mp4");
    CHECK(shots[1].orientation == Orientation::Portrait);  // rotated 90°
    CHECK_THAT(shots[1].speech_share, WithinAbs(0.75, 1e-9));
    CHECK(shots[1].category == ShotCategory::TalkingHead);
    CHECK(shots[2].orientation == Orientation::Portrait);
    CHECK(shots[2].major_problems() == "goyang berat, buram berat");
    CHECK_FALSE(shots[2].usable());
    CHECK(category_label(ShotCategory::TalkingHead) == "bicara ke kamera");
    CHECK(issue_label(IssueType::TooDark) == "terlalu gelap");
}

TEST_CASE("ShotMatcher: done, retake, pending, one scene per item", "[shots]") {
    std::vector<ClassifiedShot> shots;
    const auto add = [&](std::string id, int day, ShotCategory c, double dur, double score = 15,
                         Orientation o = Orientation::Landscape, std::vector<QualityIssue> issues = {}) {
        ClassifiedShot s;
        s.scene_id = id;
        s.clip_id = "clip-" + id;
        s.clip_name = id + ".mp4";
        s.end_s = dur;
        s.day = day;
        s.category = c;
        s.score = score;
        s.orientation = o;
        s.issues = std::move(issues);
        shots.push_back(std::move(s));
    };
    add("e1", 1, ShotCategory::Drone, 8);
    add("r1", 1, ShotCategory::Reaction, 5, 20);
    add("r2", 1, ShotCategory::Reaction, 5, 10);
    add("t1", 1, ShotCategory::TalkingHead, 3);
    add("k1", 1, ShotCategory::Food, 6, 15, Orientation::Landscape,
        {{IssueType::TooDark, IssueSeverity::Major, 1, ""}});
    add("v1", 2, ShotCategory::Reaction, 6, 15, Orientation::Portrait);

    ShotList list;
    list.items = {shot("est", 1, ShotCategory::Establishing),
                  shot("bagus", 1, ShotCategory::Reaction, ShotPriority::Good),
                  shot("wajib", 1, ShotCategory::Reaction),
                  shot("bicara", 1, ShotCategory::TalkingHead, ShotPriority::Required, 8),
                  shot("makan", 1, ShotCategory::Food),
                  shot("hari2", 2, ShotCategory::Reaction),
                  shot("bebas", 2, ShotCategory::Reaction, ShotPriority::Optional, 3, Orientation::Any),
                  shot("hari3", 3, ShotCategory::Closing)};
    list.items[0].checked = true;
    list.items[7].checked = true;
    auto summary = match_shots(list, shots);
    REQUIRE(summary.has_value());
    CHECK(summary->days_with_footage == std::vector<int>{1, 2});
    CHECK(item_of(list, "est").status == ShotStatus::Done);  // drone counts as establishing
    CHECK(item_of(list, "est").match_reason == "e1.mp4 0:00–0:08");
    // Required items choose first: the best reaction goes to "wajib".
    CHECK(item_of(list, "wajib").matched_clips == std::vector<std::string>{"clip-r1"});
    CHECK(item_of(list, "bagus").matched_clips == std::vector<std::string>{"clip-r2"});
    CHECK(item_of(list, "bicara").status == ShotStatus::Retake);
    CHECK_THAT(*item_of(list, "bicara").match_reason, ContainsSubstring("hanya 3.0 dtk, butuh minimal 8 dtk"));
    CHECK_THAT(*item_of(list, "makan").match_reason, ContainsSubstring("terlalu gelap berat"));
    CHECK(item_of(list, "hari2").status == ShotStatus::Retake);
    CHECK_THAT(*item_of(list, "hari2").match_reason, ContainsSubstring("direkam vertikal, butuh horizontal"));
    CHECK(item_of(list, "bebas").status == ShotStatus::Done);  // any orientation
    CHECK(item_of(list, "hari3").status == ShotStatus::Pending);

    auto b = brief(3);
    ShotBalance balance;
    balance.min_share = {{"reaksi", 0.5}, {"detail", 0.1}};
    balance.per_day = {ShotCategory::Establishing};
    const auto report = build_gap_report(list, *summary, shots, balance, b, "2026-07-11T20:00:00Z");
    CHECK(report.fulfilled == std::vector<std::string>{"est", "bagus", "wajib", "bebas"});
    REQUIRE(report.retake.size() == 3);
    CHECK(report.missing.empty());
    CHECK(report.upcoming == std::vector<std::string>{"hari3"});
    CHECK(report.checked_not_found == std::vector<std::string>{"hari3"});
    CHECK(report.next_day == 3);
    CHECK(report.days_with_footage == std::vector<int>{1, 2});
    CHECK_THAT(report.summary, ContainsSubstring("Shot wajib terpenuhi 2 dari 5 (40%) untuk hari 1–2"));
    CHECK(report.stats.at("reaksi").count == 3);
    CHECK_THAT(report.stats.at("reaksi").seconds, WithinAbs(16.0, 1e-9));
    CHECK_FALSE(report.stats.contains("kuliner"));  // too dark: not usable
    const auto imbalance = test::join_lines(report.imbalance);
    CHECK_THAT(imbalance, ContainsSubstring("Shot detail baru 0%"));
    CHECK_THAT(imbalance, ContainsSubstring("Hari ke-2 belum ada shot establishing"));
    CHECK_THAT(report.suggestions.front(), ContainsSubstring("Ulangi \"shot bicara\""));
    CHECK_THAT(report.suggestions.back(), ContainsSubstring("Hari ke-3: 1 shot wajib"));
    CHECK(report.suggestions.size() <= 6);

    const auto md = gap_report_markdown(report, list, b);
    CHECK_THAT(md, ContainsSubstring("## Saran untuk hari ke-3"));
    CHECK_THAT(md, ContainsSubstring("## Perlu diulang"));
    CHECK_THAT(md, ContainsSubstring("## Dicentang di lokasi, belum ditemukan di footage"));
    CHECK_THAT(md, ContainsSubstring("| reaksi | 3 | 16 |"));
}

TEST_CASE("ShotMatcher asks the chooser and respects its answer", "[shots]") {
    std::vector<ClassifiedShot> shots(3);
    for (std::size_t i = 0; i < shots.size(); ++i) {
        shots[i].scene_id = "s" + std::to_string(i);
        shots[i].clip_id = "c" + std::to_string(i);
        shots[i].end_s = 5;
        shots[i].category = ShotCategory::Reaction;
        shots[i].score = static_cast<double>(10 - i);
    }
    ShotList list;
    list.items = {shot("lari", 1, ShotCategory::Reaction), shot("tawa", 1, ShotCategory::Reaction)};
    std::vector<std::size_t> offered;
    const MatchChooser chooser = [&](const ShotItem& item,
                                     const std::vector<const ClassifiedShot*>& candidates) -> Result<MatchChoice> {
        offered.push_back(candidates.size());
        if (item.id == "lari") {
            return MatchChoice{"s2", ""};
        }
        return MatchChoice{std::nullopt, "Tidak ada anak yang tertawa."};
    };
    auto summary = match_shots(list, shots, chooser);
    REQUIRE(summary.has_value());
    CHECK(summary->used_choices == 2);
    CHECK(offered == std::vector<std::size_t>{3, 2});  // s2 is taken for the second item
    CHECK(item_of(list, "lari").matched_clips == std::vector<std::string>{"c2"});
    CHECK(item_of(list, "tawa").status == ShotStatus::Pending);
    CHECK(item_of(list, "tawa").match_reason == "Tidak ada anak yang tertawa.");

    const MatchChooser failing = [](const ShotItem&, const std::vector<const ClassifiedShot*>&) -> Result<MatchChoice> {
        return make_error(ErrorCode::Network, "Ollama tidak bisa dihubungi");
    };
    CHECK(match_shots(list, shots, failing).error().code == ErrorCode::Network);
}

TEST_CASE("gap report without footage, and when everything is there", "[shots]") {
    ShotList list;
    list.items = {shot("a", 1, ShotCategory::Establishing)};
    auto summary = match_shots(list, {});
    const auto empty = build_gap_report(list, *summary, {}, {}, brief(2), "2026-07-10T20:00:00Z");
    CHECK(empty.next_day == 1);
    CHECK(empty.upcoming == std::vector<std::string>{"a"});
    CHECK_THAT(empty.summary, ContainsSubstring("Belum ada scene"));
    CHECK_THAT(empty.suggestions.back(), ContainsSubstring("Hari ke-1"));

    ClassifiedShot s;
    s.scene_id = "s";
    s.clip_id = "c";
    s.end_s = 10;
    s.category = ShotCategory::Establishing;  // unknown day: matches any day
    summary = match_shots(list, {s});
    const auto done = build_gap_report(list, *summary, {s}, {}, brief(1), "2026-07-10T20:00:00Z");
    CHECK(done.fulfilled == std::vector<std::string>{"a"});
    CHECK_FALSE(done.next_day.has_value());
    CHECK_THAT(done.suggestions.front(), ContainsSubstring("lengkap"));
}

TEST_CASE("shot list as a printable checklist", "[shots]") {
    const auto tpl = beach();
    const auto b = brief(2);
    auto list = expand_template(tpl, {}, b);
    list.items.front().checked = true;
    list.items.front().note = "ombak besar";
    const auto md = shot_list_markdown(list, b);
    CHECK_THAT(md, ContainsSubstring("# Shot list: Pantai Contoh Fiktif"));
    CHECK_THAT(md, ContainsSubstring("## Hari ke-1 (2026-07-10)"));
    CHECK_THAT(md, ContainsSubstring("\n\n## Hari ke-2 (2026-07-11)\n\n"));
    CHECK_THAT(md, ContainsSubstring("- [x] **wajib**"));
    CHECK_THAT(md, ContainsSubstring("Catatan: ombak besar"));
    CHECK_THAT(md, ContainsSubstring("## Keselamatan"));
}

TEST_CASE("offline sync: newer change wins, conflicts are reported", "[shots][sync]") {
    ShotList list;
    list.items = {shot("a", 1, ShotCategory::Establishing), shot("b", 1, ShotCategory::Reaction)};
    list.items[1].checked = true;
    list.items[1].updated_at = "2026-07-10T09:00:00Z";
    list.revision = 4;

    std::vector<ShotChange> changes = {
        {"b", false, std::nullopt, "2026-07-10T08:00:00.123Z"},  // older than the server: conflict
        {"a", true, std::string("dari HP"), "2026-07-10T08:30:00Z"},
        {"hilang", true, std::nullopt, "2026-07-10T08:31:00Z"},  // item removed
        {"a", true, std::nullopt, "2026-07-10T08:32:00Z"},       // same value: nothing to do
    };
    auto result = sync_shot_changes(list, changes, "2026-07-10T10:00:00Z");
    REQUIRE(result.has_value());
    CHECK(result->applied == 1);
    REQUIRE(result->conflicts.size() == 2);
    CHECK(result->conflicts[0].item_id == "b");
    CHECK_THAT(result->conflicts[0].reason, ContainsSubstring("perangkat lain"));
    CHECK(result->conflicts[1].item_id == "hilang");
    CHECK(list.revision == 5);
    CHECK(list.updated_at == "2026-07-10T10:00:00Z");
    CHECK(item_of(list, "a").checked);
    CHECK(item_of(list, "a").note == "dari HP");
    CHECK(item_of(list, "a").checked_at == "2026-07-10T08:30:00Z");
    CHECK(item_of(list, "b").checked);

    // A newer change from the phone wins; an empty note clears it.
    result = sync_shot_changes(list, {{"b", false, std::string(""), "2026-07-10T09:30:00Z"}}, "2026-07-10T10:01:00Z");
    CHECK(result->applied == 1);
    CHECK_FALSE(item_of(list, "b").checked);
    result = sync_shot_changes(list, {{"a", std::nullopt, std::string(""), "2026-07-10T09:31:00Z"}}, "x");
    CHECK_FALSE(item_of(list, "a").note.has_value());
    CHECK(list.revision == 7);

    // Nothing applied: revision unchanged.
    result = sync_shot_changes(list, {}, "2026-07-10T11:00:00Z");
    CHECK(result->applied == 0);
    CHECK(list.revision == 7);

    std::vector<SyncConflict> conflicts;
    CHECK(apply_shot_change(list, {"a", true, std::nullopt, "kemarin"}, conflicts).error().code ==
          ErrorCode::InvalidArgument);
    CHECK(apply_shot_change(list, {"a", std::nullopt, std::nullopt, "2026-07-10T09:00:00Z"}, conflicts).error().code ==
          ErrorCode::InvalidArgument);
    CHECK(apply_shot_change(list, {"a", std::nullopt, std::string(501, 'x'), "2026-07-10T09:00:00Z"}, conflicts)
              .error()
              .code == ErrorCode::InvalidArgument);
}

TEST_CASE("ticks carry over to a regenerated list", "[shots][sync]") {
    ShotList old;
    old.items = {shot("h1-a", 1, ShotCategory::Establishing), shot("h1-b", 1, ShotCategory::Reaction)};
    old.items[0].checked = true;
    old.items[0].note = "sudah";
    ShotList next;
    next.items = {shot("h1-a", 1, ShotCategory::Establishing), shot("h1-c", 1, ShotCategory::Detail)};
    carry_over_checks(old, next);
    CHECK(next.items[0].checked);
    CHECK(next.items[0].note == "sudah");
    CHECK_FALSE(next.items[1].checked);
}

TEST_CASE("ShotStats: seconds used by the final edit and history for the planner", "[shots]") {
    SceneList scenes;
    scenes.scenes = {scene("s1", "c1", 0, 10, ShotCategory::Establishing),
                     scene("s2", "c1", 10, 20, ShotCategory::Reaction), scene("s3", "c2", 0, 5, std::nullopt)};
    EditPlan plan;
    PlanSection section;
    section.segments = {{"g1", SegmentKind::Clip, "c1", 5.0, 15.0, "", std::nullopt, std::nullopt},
                        {"g2", SegmentKind::Clip, "c2", 0.0, 5.0, "", std::nullopt, std::nullopt},
                        {"g3", SegmentKind::Narration, "", 0.0, 3.0, "", std::nullopt, std::nullopt}};
    plan.sections = {section};
    const auto used = used_seconds(plan, scenes);
    CHECK(used.size() == 2);
    CHECK_THAT(used.at("establishing"), WithinAbs(5.0, 1e-9));
    CHECK_THAT(used.at("reaksi"), WithinAbs(5.0, 1e-9));

    ShotHistory history;
    CHECK_THAT(history_summary(history, Theme::Beach), ContainsSubstring("belum ada video"));
    for (int i = 0; i < 7; ++i) {
        history.videos.push_back({"p" + std::to_string(i),
                                  Theme::Beach,
                                  {},
                                  "2026-07-10T20:00:00Z",
                                  {{"reaksi", 30.0}, {"establishing", 10.0}},
                                  10,
                                  9});
    }
    history.videos.push_back({"gunung", Theme::Mountain, {}, "2026-07-10T20:00:00Z", {{"detail", 99.0}}, 1, 0});
    const auto text = history_summary(history, Theme::Beach);
    CHECK_THAT(text, ContainsSubstring("Dari 5 video terakhir"));
    CHECK_THAT(text, ContainsSubstring("reaksi 75%, establishing 25%"));
    CHECK_THAT(text, ContainsSubstring("rata-rata 90%"));
}
