#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/TripData.hpp"
#include "core/Cards.hpp"
#include "core/CropPath.hpp"
#include "core/Document.hpp"
#include "core/Format.hpp"
#include "core/PlanValidator.hpp"
#include "core/ProjectStore.hpp"
#include "services/PersonDetector.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

std::string messages(const std::vector<FormatIssue>& issues) {
    std::string out;
    for (const auto& i : issues) {
        out += i.field + ": " + i.message + "\n";
    }
    return out;
}

VideoFormat simple_format() {
    VideoFormat f;
    f.id = "uji";
    f.name = "Uji";
    f.target_duration_s = 120.0;
    f.min_duration_s = 60.0;
    f.end_screen_s = 10.0;
    f.sections = {
        {"pembuka", "Pembuka", 0.2, false, ""}, {"isi", "Isi", 0.6, false, ""}, {"penutup", "Penutup", 0.2, false, ""}};
    f.music_moods = {"santai"};
    return f;
}

}  // namespace

// ------------------------------------------------------------------ formats

TEST_CASE("every built-in format passes the structure check", "[format][theme]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    const auto ids = format_ids(paths);
    for (const char* id : {"panduan_keluarga", "petualangan_keluarga", "shorts", "sinematik", "peringkat_versi_anak"}) {
        INFO(id);
        CHECK(std::ranges::find(ids, id) != ids.end());
        auto f = load_format(paths, id);
        INFO((f ? std::string() : f.error().message + "\n" + f.error().detail));
        REQUIRE(f.has_value());
        CHECK(validate_format(*f).empty());
        CHECK_FALSE(f->title_patterns.empty());
        CHECK(default_format_document(id).has_value());
    }
    auto shorts = load_format(paths, "shorts");
    REQUIRE(shorts.has_value());
    CHECK(shorts->portrait());
    CHECK(shorts->outputs == 3);
    CHECK(shorts->planner == FormatPlanner::Shorts);
    CHECK(shorts->wide_clips == WideClips::FollowPeople);
    CHECK(shorts->target_duration_s <= 60.0);
    auto guide = load_format(paths, "panduan_keluarga");
    REQUIRE(guide.has_value());
    CHECK(guide->cards.biaya == "rekap");
    CHECK(guide->cards.nilai_anak == "penutup");
    // An output id loads its format; ids never leave data/formats/.
    CHECK(load_format(paths, "shorts-2")->id == "shorts");
    for (const char* bad : {"../config", "a/b", "", "Shorts"}) {
        INFO(bad);
        auto f = load_format(paths, bad);
        REQUIRE_FALSE(f.has_value());
        CHECK(f.error().code == ErrorCode::InvalidArgument);
    }
    CHECK_FALSE(default_format_document("buatan_sendiri").has_value());
}

TEST_CASE("the format validator explains each structure problem", "[format][theme]") {
    CHECK(validate_format(simple_format()).empty());

    auto f = simple_format();
    f.sections[1].share = 0.5;  // 90%
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("100%, sekarang 90%"));

    f = simple_format();
    f.sections[2].id = "isi";
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("sections.2.id: Id bagian \"isi\" dipakai"));

    f = simple_format();
    f.sections.push_back({"kecil", "Kecil", 0.005, true, ""});
    f.sections[1].share = 0.595;
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("\"Kecil\" terlalu kecil"));

    f = simple_format();
    for (auto& s : f.sections) {
        s.optional = true;
    }
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("Minimal satu bagian harus wajib"));

    f = simple_format();
    f.min_duration_s = 200.0;
    f.max_duration_s = 100.0;
    const auto both = messages(validate_format(f));
    CHECK_THAT(both, ContainsSubstring("min_duration_s"));
    CHECK_THAT(both, ContainsSubstring("max_duration_s"));

    f = simple_format();
    f.end_screen_s = 40.0;
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("End screen"));

    f = simple_format();
    f.min_segment_s = 50.0;
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("Segmen minimal"));

    f = simple_format();
    f.planner = FormatPlanner::Shorts;
    f.outputs = 2;
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("hanya untuk format vertikal"));
    f.planner = FormatPlanner::Story;
    CHECK_THAT(messages(validate_format(f)), ContainsSubstring("outputs:"));

    f = simple_format();
    f.cards.biaya = "rekap";
    f.extra_shots = {{"a", models::ShotCategory::Reaction, std::nullopt, "x", ""},
                     {"a", models::ShotCategory::Reaction, std::nullopt, "y", ""}};
    const auto cards = messages(validate_format(f));
    CHECK_THAT(cards, ContainsSubstring("Kartu biaya memakai bagian \"rekap\""));
    CHECK_THAT(cards, ContainsSubstring("shot tambahan \"a\""));
}

TEST_CASE("a format from the editor is checked, saved as YAML and reset", "[format][theme]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    auto doc = default_format_document("sinematik");
    REQUIRE(doc.has_value());
    (*doc)["target_duration_s"] = 240;
    REQUIRE(save_format(paths, "sinematik", *doc).has_value());
    const auto file = paths.data_dir() / "formats" / "sinematik.yaml";
    CHECK_THAT(test::read_file(file), ContainsSubstring("# Format video"));
    CHECK(load_format(paths, "sinematik")->target_duration_s == 240.0);

    auto wrong_id = save_format(paths, "lain", *doc);
    REQUIRE_FALSE(wrong_id.has_value());
    CHECK_THAT(wrong_id.error().message, ContainsSubstring("\"lain\""));

    (*doc)["sections"][0]["share"] = 0.9;
    auto bad = save_format(paths, "sinematik", *doc);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().code == ErrorCode::Validation);
    CHECK_THAT(bad.error().detail, ContainsSubstring("100%"));
    CHECK(load_format(paths, "sinematik")->target_duration_s == 240.0);  // the old file stays

    auto own = *doc;
    own["id"] = "vlog_kilat";
    own["sections"][0]["share"] = default_format_document("sinematik")->at("sections")[0]["share"];
    REQUIRE(save_format(paths, "vlog_kilat", own).has_value());
    const auto ids = format_ids(paths);
    CHECK(std::ranges::find(ids, "vlog_kilat") != ids.end());
}

TEST_CASE("project outputs list the main format, extras and every Short", "[format][outputs]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    models::Project p;
    p.id = "trip";
    p.format = "panduan_keluarga";
    p.extra_formats = {"shorts", "sinematik", "shorts"};
    auto outputs = project_outputs(paths, p);
    REQUIRE(outputs.has_value());
    REQUIRE(outputs->size() == 5);
    CHECK((*outputs)[0].main);
    CHECK((*outputs)[0].index == 0);
    CHECK((*outputs)[1].id == "shorts-1");
    CHECK((*outputs)[3].id == "shorts-3");
    CHECK((*outputs)[4].id == "sinematik");
    CHECK_FALSE((*outputs)[4].main);

    p.extra_formats = {"tidak_ada"};
    CHECK_FALSE(project_outputs(paths, p).has_value());
}

TEST_CASE("the plan validator enforces a format's maximum length", "[format][plan]") {
    auto f = simple_format();
    f.max_duration_s = 125.0;
    models::ClipList clips;
    models::Clip c;
    c.id = "a";
    c.duration_s = 400.0;
    clips.clips.push_back(c);
    const auto ctx = make_plan_context(f, 120.0, clips, nullptr, nullptr, {});
    models::EditPlan plan;
    plan.format = "uji";
    plan.target_duration_s = 120.0;
    plan.end_screen_s = 10.0;
    double at = 0.0;
    for (const auto& [id, length] :
         std::vector<std::pair<std::string, double>>{{"pembuka", 27}, {"isi", 80}, {"penutup", 27}}) {
        models::PlanSection s;
        s.id = id;
        s.title = id;
        s.music_mood = "santai";
        s.segments.push_back(
            {id + "-1", models::SegmentKind::Clip, "a", at, at + length, "", std::nullopt, std::nullopt});
        at += length;
        plan.sections.push_back(s);
    }
    std::string all;
    for (const auto& i : validate_plan(plan, ctx)) {
        all += i.message + "\n";
    }
    CHECK_THAT(all, ContainsSubstring("melebihi batas format Uji"));
}

// ------------------------------------------------------------------ crop 9:16

TEST_CASE("the 9:16 crop window follows the people", "[crop]") {
    constexpr double kWindow = 0.316;  // 1080x1920 out of a 16:9 source
    CHECK_FALSE(people_center({}, kWindow).has_value());
    const PersonBox left{0.10, 0.2, 0.10, 0.6, 0.9};
    const PersonBox right{0.30, 0.2, 0.10, 0.6, 0.6};
    CHECK_THAT(*people_center({left}, kWindow), WithinAbs(0.15, 1e-9));
    const double group = *people_center({left, right}, kWindow);
    CHECK(group > 0.15);
    CHECK(group < 0.35);
    // A group wider than the window: follow the biggest person.
    const PersonBox far{0.85, 0.1, 0.10, 0.8, 0.9};
    CHECK_THAT(*people_center({left, far}, kWindow), WithinAbs(0.90, 1e-9));

    // Nobody seen: the centre.
    const auto middle = crop_path({{0.0, {}}, {0.5, {}}}, kWindow);
    REQUIRE(middle.size() == 1);
    CHECK(middle.front().center == 0.5);
    CHECK(crop_path({}, kWindow).front().center == 0.5);

    // A person standing still: one key, clamped so the window stays inside the frame.
    std::vector<CropSample> still;
    for (int i = 0; i < 6; ++i) {
        still.push_back({i * 0.5, {{0.0, 0.2, 0.06, 0.6, 0.9}}});
    }
    const auto clamped = crop_path(still, kWindow);
    REQUIRE(clamped.size() == 1);
    CHECK_THAT(clamped.front().center, WithinAbs(kWindow / 2.0, 1e-9));

    // A person walking across: the window moves, but never faster than the limit.
    std::vector<CropSample> walk;
    for (int i = 0; i <= 10; ++i) {
        const double x = 0.1 + 0.08 * i;
        walk.push_back({i * 0.5, {{x, 0.2, 0.08, 0.6, 0.9}}});
    }
    const auto moving = crop_path(walk, kWindow);
    REQUIRE(moving.size() > 2);
    for (std::size_t i = 1; i < moving.size(); ++i) {
        const double dt = moving[i].t_s - moving[i - 1].t_s;
        CHECK(std::abs(moving[i].center - moving[i - 1].center) <= kCropMaxSpeed * dt + 1e-9);
        CHECK(moving[i].center >= kWindow / 2.0 - 1e-9);
        CHECK(moving[i].center <= 1.0 - kWindow / 2.0 + 1e-9);
    }
    CHECK(moving.back().center > moving.front().center);
    // Someone briefly missed by the detector does not send the window back to the middle.
    walk[5].people.clear();
    const auto held = crop_path(walk, kWindow);
    for (const auto& k : held) {
        CHECK(k.center < 0.95);
    }
}

TEST_CASE("the crop path becomes an ffmpeg x expression", "[crop]") {
    CHECK(crop_x_expression({{0.0, 0.5}}, 3414, 1080) == "1167");
    CHECK(crop_x_expression({{0.0, 0.0}}, 3414, 1080) == "0");
    CHECK(crop_x_expression({}, 3414, 1080) == "1167");
    const auto expr = crop_x_expression({{0.0, 0.3}, {1.0, 0.4}, {2.0, 0.4}}, 3414, 1080);
    CHECK_THAT(expr, ContainsSubstring("if(lt(t,1),"));
    CHECK_THAT(expr, ContainsSubstring("*(t-0)"));
    CHECK(expr.find('\'') == std::string::npos);
    CHECK(expr.find(',') != std::string::npos);
}

// ------------------------------------------------------------------ cards

TEST_CASE("the cost card sums per category in rupiah", "[cards]") {
    CHECK(rupiah(0) == "Rp 0");
    CHECK(rupiah(1250000) == "Rp 1.250.000");
    CHECK(rupiah(999) == "Rp 999");
    CHECK(rupiah(-5000) == "-Rp 5.000");

    models::Costs costs;
    CHECK_FALSE(cost_card(costs).has_value());
    costs.items = {{models::CostCategory::Food, "Makan siang", 150000, std::nullopt},
                   {models::CostCategory::Ticket, "Tiket (4 orang)", 40000, 4},
                   {models::CostCategory::Transport, "Bensin", 300000, std::nullopt},
                   {models::CostCategory::Food, "Kelapa muda", 50000, std::nullopt}};
    costs.people = 4;
    const auto s = summarize_costs(costs);
    REQUIRE(s.per_category.size() == 3);
    CHECK(s.per_category[0].label == "Transportasi");
    CHECK(s.per_category[1].category == models::CostCategory::Ticket);
    CHECK(s.per_category[1].amount == 40000);
    CHECK(s.per_category[2].amount == 200000);
    CHECK(s.total == 540000);
    CHECK(s.per_person == 135000);

    const auto card = cost_card(costs);
    REQUIRE(card.has_value());
    CHECK(card->title == "Total biaya trip");
    const auto& total =
        *std::ranges::find_if(card->lines, [](const CardLine& l) { return l.kind == CardLine::Kind::Total; });
    CHECK(total.right == "Rp 540.000");
    CHECK(std::ranges::any_of(card->lines, [](const CardLine& l) { return l.right == "Rp 135.000/orang"; }));

    costs.items.push_back({models::CostCategory::Other, "", -1, 0});
    const auto problems = check_costs(costs);
    CHECK(problems.size() >= 2);
}

TEST_CASE("the kids card shows scores and short quotes, never long lists", "[cards]") {
    models::KidsRating r;
    CHECK_FALSE(kids_card(r).has_value());
    r.kids = {{"Kakak", 9, {5, 4, 5, 2}, "Ombaknya kayak ngajak main, besok ke sini lagi ya Ayah, janji?"}};
    CHECK_THAT(kid_score(r.kids[0].scores), WithinAbs(4.7, 1e-9));
    auto card = kids_card(r);
    REQUIRE(card.has_value());
    CHECK(card->title == "Nilai dari Anak-Anak");
    const auto quotes =
        std::ranges::count_if(card->lines, [](const CardLine& l) { return l.kind == CardLine::Kind::Quote; });
    CHECK(quotes >= 1);
    CHECK(quotes <= 2);
    for (const auto& l : card->lines) {
        CHECK(l.left.size() <= 64);
    }

    for (int i = 0; i < 5; ++i) {
        r.kids.push_back({"Anak " + std::to_string(i), std::nullopt, {3, 3, 3, 3}, "Seru!"});
    }
    card = kids_card(r);
    REQUIRE(card.has_value());
    CHECK(std::ranges::none_of(card->lines, [](const CardLine& l) { return l.kind == CardLine::Kind::Quote; }));
    CHECK_THAT(card->lines.back().left, ContainsSubstring("anak lainnya"));

    r.kids.push_back({"", std::nullopt, {0, 6, 3, 3}, ""});
    CHECK(check_kids_rating(r).size() >= 2);
    CHECK(wrap_words("satu dua tiga empat", 9) == std::vector<std::string>{"satu dua", "tiga", "empat"});
}

TEST_CASE("costs, kids rating and locations are saved through checks", "[cards][trip]") {
    test::StageFixture f;
    auto empty = load_costs(f.paths, f.project);
    REQUIRE(empty.has_value());
    CHECK(empty->items.empty());
    CHECK_FALSE(load_costs(f.paths, "tidak-ada").has_value());

    json costs = {
        {"currency", "IDR"},
        {"people", 4},
        {"items", {{{"category", "tiket"}, {"description", "Tiket masuk"}, {"amount", 10000}, {"people", 4}}}}};
    auto saved = save_costs(f.paths, f.project, costs);
    INFO((saved ? std::string() : saved.error().message + " " + saved.error().detail));
    REQUIRE(saved.has_value());
    CHECK_FALSE(saved->updated_at.value_or("").empty());
    CHECK(load_costs(f.paths, f.project)->items.size() == 1);
    costs["items"][0]["amount"] = -5;
    CHECK_FALSE(save_costs(f.paths, f.project, costs).has_value());

    json rating = {
        {"kids",
         {{{"role", "Adik"}, {"age", 6}, {"scores", {{"fun", 5}, {"food", 3}, {"scenery", 4}, {"tiredness", 4}}}}}}};
    auto kids = save_kids_rating(f.paths, f.project, rating);
    INFO((kids ? std::string() : kids.error().message + " " + kids.error().detail));
    REQUIRE(kids.has_value());
    CHECK(load_kids_rating(f.paths, f.project)->kids.front().role == "Adik");
    rating["kids"][0]["scores"]["fun"] = 9;
    CHECK_FALSE(save_kids_rating(f.paths, f.project, rating).has_value());

    CHECK(load_locations(f.paths)->locations.empty());
    json places = {{"locations",
                    {{{"id", "pantai-contoh"},
                      {"name", "Pantai Contoh"},
                      {"theme", "pantai"},
                      {"latitude", -8.1},
                      {"longitude", 110.5}},
                     {{"id", "bukit"}, {"name", "Bukit Contoh"}, {"theme", "pegunungan"}}}}};
    auto lib = save_locations(f.paths, places);
    INFO((lib ? std::string() : lib.error().message + " " + lib.error().detail));
    REQUIRE(lib.has_value());
    const auto stamp = lib->locations[1].updated_at;
    CHECK_FALSE(stamp.value_or("").empty());
    places["locations"][0]["name"] = "Pantai Contoh Baru";
    auto again = save_locations(f.paths, places);
    REQUIRE(again.has_value());
    CHECK(again->locations[1].updated_at == stamp);  // unchanged place keeps its time

    places["locations"][1]["id"] = "pantai-contoh";
    places["locations"][1]["latitude"] = -7.0;
    auto dup = save_locations(f.paths, places);
    REQUIRE_FALSE(dup.has_value());
    CHECK_THAT(dup.error().detail, ContainsSubstring("lebih dari sekali"));
    CHECK_THAT(dup.error().detail, ContainsSubstring("lintang dan bujur"));
}

TEST_CASE("project formats can be changed to add Shorts", "[format][trip]") {
    test::StageFixture f;
    auto changed = change_project_formats(f.paths, f.project, "panduan_keluarga", {"shorts"});
    REQUIRE(changed.has_value());
    CHECK(load_project(f.paths, f.project)->extra_formats == std::vector<std::string>{"shorts"});
    CHECK_FALSE(change_project_formats(f.paths, f.project, "panduan_keluarga", {"shorts", "shorts"}).has_value());
    CHECK_FALSE(change_project_formats(f.paths, f.project, "panduan_keluarga", {"panduan_keluarga"}).has_value());
    CHECK_FALSE(change_project_formats(f.paths, f.project, "panduan_keluarga", {"../x"}).has_value());
    CHECK_FALSE(change_project_formats(f.paths, "tidak-ada", "panduan_keluarga", {}).has_value());
}

TEST_CASE("the person detector explains a missing or broken model", "[crop]") {
    test::TempDir dir;
    ShortsConfig cfg;
    auto missing = person_model_files(dir.path(), cfg);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == ErrorCode::NotFound);
    CHECK_THAT(missing.error().message, ContainsSubstring("09-format-tema.md"));
    CHECK_FALSE(dnn_person_detector(dir.path(), cfg)().has_value());
    ShortsConfig empty = cfg;
    empty.person_model.clear();
    CHECK_FALSE(person_model_files(dir.path(), empty).has_value());

    // Files that are not a model: a clear error instead of a crash.
    test::write_file(dir.path() / cfg.person_model, "bukan model");
    test::write_file(dir.path() / cfg.person_model_config, "bukan pbtxt");
    REQUIRE(person_model_files(dir.path(), cfg).has_value());
    auto broken = dnn_person_detector(dir.path(), cfg)();
    REQUIRE_FALSE(broken.has_value());
    CHECK(broken.error().code == ErrorCode::Process);
}
