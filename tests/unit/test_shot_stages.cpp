#include <deque>
#include <functional>
#include <map>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "core/Prompt.hpp"
#include "core/Schema.hpp"
#include "core/ShotTemplate.hpp"
#include "core/TimeUtil.hpp"
#include "stages/ShotStages.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

// Answers per task, in order; the last answer repeats. An answer {"error": "..."} fails the call.
struct Script {
    std::map<std::string, std::deque<json>> answers;
    std::map<std::string, std::vector<LlmRequest>> requests;
    std::function<void(const std::string& task)> on_call;  // e.g. a phone ticking during the evaluation
};

class ScriptedLlm final : public ILlmProvider {
public:
    ScriptedLlm(Script& script, std::string task) : script_(script), task_(std::move(task)) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        script_.requests[task_].push_back(request);
        if (script_.on_call) {
            script_.on_call(task_);
        }
        auto& queue = script_.answers[task_];
        REQUIRE_FALSE(queue.empty());
        json answer = queue.front();
        if (queue.size() > 1) {
            queue.pop_front();
        }
        if (answer.contains("error")) {
            return make_error(ErrorCode::Network, answer.at("error").get<std::string>());
        }
        return LlmResponse{answer, {"ollama", "palsu", request.prompt, request.prompt_version}};
    }

private:
    Script& script_;
    std::string task_;
};

json added_json(int day, const std::string& category, const std::string& priority, const std::string& description,
                const std::string& tips = "Pegang kamera dengan dua tangan.") {
    return {{"day", day}, {"category", category}, {"priority", priority}, {"description", description}, {"tips", tips}};
}

json plan_answer(json changes = json::array(), json added = json::array()) {
    return {{"changes", std::move(changes)}, {"added", std::move(added)}};
}

struct ShotFixture : test::StageFixture {
    Script script;

    ShotFixture() {
        auto p = load_project(paths, project);
        REQUIRE(p.has_value());
        p->theme = models::Theme::Beach;
        REQUIRE(save_project(paths, *p).has_value());
    }

    models::Brief brief(int days = 2) {
        models::Brief b;
        b.destination = "Pantai Contoh Fiktif";
        b.start_date = "2026-07-10";
        b.days = days;
        b.members = {{"Budi", "Ayah", 38}, {"Sari", "Kakak", 9}};
        b.activities = {"main pasir"};
        b.location_notes = "Tiket Rp10.000.";
        return b;
    }

    void save(const models::Brief& b) { REQUIRE(save_brief(paths, project, b).has_value()); }

    LlmProviderFactory llm() {
        return [this](std::string_view task) -> Result<std::unique_ptr<ILlmProvider>> {
            if (script.answers[std::string(task)].empty()) {
                return make_error(ErrorCode::Network, "Ollama tidak bisa dihubungi di http://127.0.0.1:9.");
            }
            return std::unique_ptr<ILlmProvider>(std::make_unique<ScriptedLlm>(script, std::string(task)));
        };
    }

    models::ShotList list() {
        auto l = load_shot_list(paths, project);
        REQUIRE(l.has_value());
        return *l;
    }
};

const models::ShotItem* find(const models::ShotList& list, std::string_view id) {
    const auto it = std::ranges::find_if(list.items, [&](const models::ShotItem& i) { return i.id == id; });
    return it == list.items.end() ? nullptr : &*it;
}

}  // namespace

TEST_CASE("brief: saved with checks, missing brief explains what to do", "[shots][stage]") {
    ShotFixture f;
    auto missing = load_brief(f.paths, f.project);
    REQUIRE_FALSE(missing.has_value());
    CHECK_THAT(missing.error().message, ContainsSubstring("Rencana Rekam"));

    auto b = f.brief();
    b.destination = "";
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("tujuan"));
    b = f.brief();
    b.days = 0;
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("1–60 hari"));
    b = f.brief();
    b.start_date = "10-07-2026";
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("TTTT-BB-HH"));
    b = f.brief();
    b.utc_offset_h = 20;
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("WIB"));
    b = f.brief();
    b.members.clear();
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("anggota"));
    b = f.brief();
    b.members[0].role = "";
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("nama dan peran"));
    b = f.brief();
    b.subtypes = {"kawah"};
    CHECK_THAT(save_brief(f.paths, f.project, b).error().message, ContainsSubstring("tidak ada di template"));
    CHECK(save_brief(f.paths, "tidak-ada", f.brief()).error().code == ErrorCode::NotFound);

    f.save(f.brief());
    CHECK(load_brief(f.paths, f.project)->destination == "Pantai Contoh Fiktif");
    CHECK(brief_hash(f.brief()) == brief_hash(f.brief()));
    auto other = f.brief();
    other.days = 3;
    CHECK(brief_hash(other) != brief_hash(f.brief()));
}

TEST_CASE("ShotPlanStage without AI uses the template and keeps ticks", "[shots][stage]") {
    ShotFixture f;
    f.save(f.brief());
    ShotPlanStage stage(f.llm(), false);
    auto ctx = f.ctx();
    CHECK_FALSE(stage.is_complete(ctx));
    REQUIRE(stage.run(ctx).has_value());
    auto list = f.list();
    CHECK(list.template_id == "pantai");
    CHECK(list.revision == 0);
    CHECK(list.brief_hash == brief_hash(f.brief()));
    CHECK_FALSE(list.generated_by.has_value());
    CHECK(find(list, "h1-reaksi_melihat_laut") != nullptr);
    CHECK(stage.is_complete(ctx));
    CHECK_THAT(f.progress.back().message, ContainsSubstring("Shot list siap"));
    CHECK(f.script.requests.empty());

    // Tick an item, change the brief, make the list again: the tick survives.
    REQUIRE(f.list().items.front().id == "h1-reaksi_melihat_laut");
    list.items.front().checked = true;
    REQUIRE(save_document(f.project_dir() / "shotlist.json", list).has_value());
    auto b = f.brief();
    b.days = 3;
    f.save(b);
    CHECK_FALSE(stage.is_complete(ctx));
    REQUIRE(stage.run(ctx).has_value());
    const auto again = f.list();
    CHECK(again.revision == 1);
    CHECK(find(again, "h1-reaksi_melihat_laut")->checked);
    CHECK(find(again, "h3-kesan_keluarga") != nullptr);
    CHECK(fs::exists(f.project_dir() / "shotlist.prev.json"));
}

TEST_CASE("ShotPlanStage with AI: repairs, roles instead of names, generated_by", "[shots][stage]") {
    ShotFixture f;
    const auto b = f.brief();
    f.save(b);
    const json good = plan_answer(
        json::array(
            {{{"id", "h1-reaksi_melihat_laut"}, {"description", "Reaksi Kakak saat pertama kali melihat laut."}},
             {{"id", "h1-timelapse_ombak"}, {"remove", true}},
             {{"id", "h1-jejak_kaki"}, {"tips", "Rekam dari bawah, sejajar pasir."}}}),
        json::array({added_json(1, "detail", "bagus", "Kakak menulis di pasir")}));
    const json bad =
        plan_answer(json::array({{{"id", "h1-reaksi_melihat_laut"}, {"remove", true}},  // required
                                 {{"id", "h9-tidak_ada"}, {"description", "Shot yang tidak ada"}}}),
                    json::array({added_json(2, "detail", "opsional", "Papan tiket", "Harga tiket Rp 50.000")}));
    f.script.answers["shot_plan"] = {bad, good};

    ShotPlanStage stage(f.llm(), true);
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    const auto list = f.list();
    REQUIRE(list.generated_by.has_value());
    CHECK(list.generated_by->prompt == "shot_plan");
    REQUIRE(find(list, "h1-kakak_menulis_di_pasir") != nullptr);
    CHECK(find(list, "h1-kakak_menulis_di_pasir")->orientation == models::Orientation::Landscape);
    CHECK(find(list, "h1-reaksi_melihat_laut")->description == "Reaksi Kakak saat pertama kali melihat laut.");
    CHECK(find(list, "h1-jejak_kaki")->tips == "Rekam dari bawah, sejajar pasir.");
    CHECK(find(list, "h1-timelapse_ombak") == nullptr);
    CHECK(std::ranges::is_sorted(list.items, {}, &models::ShotItem::day));
    REQUIRE(f.script.requests["shot_plan"].size() == 2);
    const auto& first = f.script.requests["shot_plan"][0].user;
    CHECK_THAT(first, ContainsSubstring("Ayah (38 th), Kakak (9 th)"));
    CHECK(first.find("Budi") == std::string::npos);  // names never go into a prompt
    CHECK_THAT(first, ContainsSubstring("Tiket Rp10.000."));
    CHECK_THAT(first, ContainsSubstring("belum ada video sebelumnya"));
    CHECK_THAT(first, ContainsSubstring("h1-reaksi_melihat_laut | wajib | reaksi | "));
    const auto& repair = f.script.requests["shot_plan"][1].user;
    CHECK_THAT(repair, ContainsSubstring("h1-reaksi_melihat_laut wajib dan tidak boleh dihapus"));
    CHECK_THAT(repair, ContainsSubstring("h9-tidak_ada tidak ada di daftar"));
    CHECK_THAT(repair, ContainsSubstring("Rp 50.000"));
}

TEST_CASE("ShotPlanStage falls back to the template and says why", "[shots][stage]") {
    ShotFixture f;
    f.save(f.brief());
    ShotPlanStage stage(f.llm(), true);
    auto ctx = f.ctx();

    SECTION("Ollama cannot be reached") {
        REQUIRE(stage.run(ctx).has_value());
        const auto list = f.list();
        CHECK_FALSE(list.generated_by.has_value());
        REQUIRE_FALSE(list.warnings.empty());
        CHECK_THAT(list.warnings.back(), ContainsSubstring("travelcut doctor"));
        CHECK_THAT(list.warnings.back(), ContainsSubstring("tidak bisa dihubungi"));
    }
    SECTION("the answer stays invalid") {
        f.script.answers["shot_plan"] = {
            plan_answer(json::array({{{"id", "h1-reaksi_melihat_laut"}, {"remove", true}}}))};
        REQUIRE(stage.run(ctx).has_value());
        CHECK(f.script.requests["shot_plan"].size() == kMaxShotRepairs + 1);
        const auto list = f.list();
        CHECK_THAT(list.warnings.back(), ContainsSubstring("masih punya"));
        CHECK(find(list, "h1-reaksi_melihat_laut") != nullptr);
    }
    SECTION("the call fails half way") {
        f.script.answers["shot_plan"] = {{{"error", "Ollama tidak menjawab dalam 300 detik"}}};
        REQUIRE(stage.run(ctx).has_value());
        CHECK_THAT(f.list().warnings.back(), ContainsSubstring("tidak menjawab"));
    }
    SECTION("cancelled") {
        f.script.answers["shot_plan"] = {plan_answer()};
        f.stop.request_stop();
        CHECK(stage.run(ctx).error().code == ErrorCode::Cancelled);
    }
}

TEST_CASE("ShotPlanStage needs a brief and a theme with a template", "[shots][stage]") {
    ShotFixture f;
    ShotPlanStage stage(f.llm(), false);
    auto ctx = f.ctx();
    CHECK(stage.run(ctx).error().code == ErrorCode::NotFound);
    f.save(f.brief());
    auto p = load_project(f.paths, f.project);
    p->theme = models::Theme::Other;
    REQUIRE(save_project(f.paths, *p).has_value());
    CHECK_THAT(stage.run(ctx).error().message, ContainsSubstring("pantai atau pegunungan"));
}

TEST_CASE("edited shot lists: revision check and validation", "[shots][stage]") {
    ShotFixture f;
    f.save(f.brief());
    ShotPlanStage stage(f.llm(), false);
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    auto list = f.list();
    list.items.back().description = "Perjalanan pulang sambil bernyanyi";
    auto saved = save_edited_shot_list(f.paths, f.project, list, 0);
    REQUIRE(saved.has_value());
    CHECK(saved->revision == 1);
    CHECK(f.list().items.back().description == "Perjalanan pulang sambil bernyanyi");

    auto stale = save_edited_shot_list(f.paths, f.project, list, 0);
    REQUIRE_FALSE(stale.has_value());
    CHECK(stale.error().code == ErrorCode::Conflict);
    CHECK_THAT(stale.error().message, ContainsSubstring("perangkat lain"));

    list.items.erase(list.items.begin());  // required item
    auto invalid = save_edited_shot_list(f.paths, f.project, list, 1);
    REQUIRE_FALSE(invalid.has_value());
    CHECK(invalid.error().code == ErrorCode::Validation);
    CHECK_THAT(invalid.error().message, ContainsSubstring("wajib"));

    CHECK(load_shot_list(f.paths, "lain").error().code == ErrorCode::NotFound);
}

namespace {

struct GapFixture : ShotFixture {
    GapFixture() {
        save(brief(2));
        ShotPlanStage plan(llm(), false);
        auto c = ctx();
        REQUIRE(plan.run(c).has_value());

        models::ClipList clips;
        const auto add_clip = [&](const std::string& id, const std::string& time) {
            models::Clip clip;
            clip.id = id;
            clip.source_path = (footage / (id + ".mp4")).string();
            clip.recorded_at = time;
            clip.width = 1920;
            clip.height = 1080;
            clip.duration_s = 30;
            clips.clips.push_back(clip);
        };
        add_clip("a", "2026-07-10T01:00:00Z");  // day 1, 08:00 WIB
        add_clip("b", "2026-07-10T08:00:00Z");
        REQUIRE(save_document(project_dir() / "clips.json", clips).has_value());

        models::SceneList scenes;
        const auto add_scene = [&](const std::string& id, const std::string& clip, double start, double end,
                                   std::optional<models::ShotCategory> cat, const std::string& description) {
            models::Scene s;
            s.id = id;
            s.clip_id = clip;
            s.start_s = start;
            s.end_s = end;
            s.category = cat;
            s.description = description;
            s.scores = models::SceneScores{5, 5, 5};
            scenes.scenes.push_back(s);
        };
        add_scene("a1", "a", 0, 10, models::ShotCategory::Establishing, "Pantai luas dari atas");
        add_scene("a2", "a", 10, 16, models::ShotCategory::Reaction, "Anak berteriak senang melihat laut");
        add_scene("b1", "b", 0, 4, std::nullopt, "Ayah bicara menghadap kamera di pantai");
        add_scene("b2", "b", 4, 10, models::ShotCategory::Travel, "Mobil di jalan menuju pantai");
        REQUIRE(save_document(project_dir() / "scenes.json", scenes).has_value());
    }
};

}  // namespace

TEST_CASE("GapStage without AI writes the report and updates the list", "[shots][stage]") {
    GapFixture f;
    GapStage stage(f.llm(), false);
    auto ctx = f.ctx();
    CHECK_FALSE(stage.is_complete(ctx));
    REQUIRE(stage.run(ctx).has_value());
    auto report = load_document<models::GapReport>(f.project_dir() / "gap_report.json");
    REQUIRE(report.has_value());
    CHECK(report->days_with_footage == std::vector<int>{1});
    CHECK(report->next_day == 2);
    CHECK_FALSE(report->generated_by.has_value());
    const auto list = f.list();
    CHECK(list.revision == 1);
    CHECK(report->shotlist_revision == 1);
    CHECK(find(list, "h1-establishing_pantai")->status == models::ShotStatus::Done);
    CHECK(find(list, "h1-reaksi_melihat_laut")->status == models::ShotStatus::Done);
    CHECK(find(list, "h1-perjalanan_berangkat")->status == models::ShotStatus::Done);
    // b1 has no category: without AI it stays unclassified, so the talk is still missing.
    CHECK(find(list, "h1-bicara_kesan_spot")->status == models::ShotStatus::Pending);
    CHECK(std::ranges::find(report->upcoming, "h2-kesan_keluarga") != report->upcoming.end());
    const auto md = test::read_file(f.project_dir() / "gap_report.md");
    CHECK_THAT(md, ContainsSubstring("# Laporan kekurangan footage: Pantai Contoh Fiktif"));
    CHECK_THAT(md, ContainsSubstring("Saran untuk hari ke-2"));
    CHECK(stage.is_complete(ctx));
    CHECK(f.script.requests.empty());
}

TEST_CASE("GapStage with AI: classify, choose, suggestions without invented facts", "[shots][stage]") {
    GapFixture f;
    f.script.answers["shot_classify"] = {
        {{"items", json::array({{{"scene_id", "b1"}, {"category", "bicara_ke_kamera"}},
                                {{"scene_id", "tidak-ada"}, {"category", "detail"}}})}}};
    f.script.answers["shot_match"] = {{{"scene_id", ""}, {"reason", "Tidak ada yang cocok."}},
                                      {{"scene_id", "a2"}, {"reason", "Anak melihat laut."}}};
    f.script.answers["gap_report"] = {
        {{"summary", "Hari pertama sudah bagus sekali."},
         {"suggestions", json::array({"Datang pagi, parkir hanya Rp5.000 di dekat pantai."})}},
        {{"summary", "Hari pertama sudah bagus sekali."},
         {"suggestions", json::array({"Besok rekam kesan keluarga sebelum pulang.", "Tambah close-up pasir."})}}};
    GapStage stage(f.llm(), true);
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    const auto list = f.list();
    CHECK(find(list, "h1-bicara_kesan_spot")->status == models::ShotStatus::Retake);  // 4 s < 8 s
    CHECK(f.script.requests["shot_classify"].size() == 1);
    CHECK_THAT(f.script.requests["shot_classify"][0].user, ContainsSubstring("b1 | 4.0 dtk | Ayah bicara"));
    CHECK_FALSE(f.script.requests["shot_match"].empty());
    CHECK_THAT(f.script.requests["shot_match"][0].user, ContainsSubstring("Scene kandidat"));

    auto report = load_document<models::GapReport>(f.project_dir() / "gap_report.json");
    REQUIRE(report.has_value());
    REQUIRE(report->generated_by.has_value());
    CHECK(report->suggestions.front() == "Besok rekam kesan keluarga sebelum pulang.");
    CHECK_THAT(report->summary, ContainsSubstring("Hari pertama sudah bagus sekali."));
    REQUIRE(f.script.requests["gap_report"].size() == 2);
    CHECK_THAT(f.script.requests["gap_report"][1].user, ContainsSubstring("Rp5.000"));
    CHECK_THAT(f.script.requests["gap_report"][0].user, ContainsSubstring("Saran untuk: hari ke-2"));
}

TEST_CASE("GapStage keeps the rule-based report when the AI fails", "[shots][stage]") {
    GapFixture f;
    f.script.answers["shot_match"] = {{{"error", "Ollama tidak bisa dihubungi"}}};
    f.script.answers["gap_report"] = {{{"summary", "Bagus sekali hari ini."},
                                       {"suggestions", json::array({"Harga tiket Rp 99.000 jadi siapkan uang."})}}};
    GapStage stage(f.llm(), true);
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    auto report = load_document<models::GapReport>(f.project_dir() / "gap_report.json");
    REQUIRE(report.has_value());
    CHECK_FALSE(report->generated_by.has_value());  // the invented price was never accepted
    CHECK(f.script.requests["gap_report"].size() == kMaxShotRepairs + 1);
    CHECK(find(f.list(), "h1-establishing_pantai")->status == models::ShotStatus::Done);  // matched without AI
}

TEST_CASE("a tick from a phone during the evaluation is kept", "[shots][stage][sync]") {
    GapFixture f;
    f.script.answers["gap_report"] = {{{"summary", "Hari pertama sudah bagus sekali."},
                                       {"suggestions", json::array({"Besok rekam kesan keluarga."})}}};
    bool ticked = false;
    f.script.on_call = [&](const std::string& task) {
        if (task == "gap_report" && !ticked) {
            ticked = true;
            auto synced = sync_offline_changes(
                f.paths, f.project, {{"h2-kesan_keluarga", true, std::string("nanti sore"), now_iso8601_utc()}});
            REQUIRE(synced.has_value());
            CHECK(synced->result.applied == 1);
        }
    };
    GapStage stage(f.llm(), true);
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    REQUIRE(ticked);
    const auto list = f.list();
    CHECK(find(list, "h2-kesan_keluarga")->checked);
    CHECK(find(list, "h2-kesan_keluarga")->note == "nanti sore");
    CHECK(find(list, "h1-establishing_pantai")->status == models::ShotStatus::Done);
    CHECK(list.revision == 2);  // the tick, then the evaluation
    auto report = load_document<models::GapReport>(f.project_dir() / "gap_report.json");
    CHECK(report->shotlist_revision == 2);
}

TEST_CASE("GapStage explains what is missing first", "[shots][stage]") {
    ShotFixture f;
    GapStage stage(f.llm(), false);
    auto ctx = f.ctx();
    CHECK_THAT(stage.run(ctx).error().message, ContainsSubstring("Brief"));
    f.save(f.brief());
    CHECK_THAT(stage.run(ctx).error().message, ContainsSubstring("Shot list"));
    ShotPlanStage plan(f.llm(), false);
    REQUIRE(plan.run(ctx).has_value());
    auto e = stage.run(ctx);
    REQUIRE_FALSE(e.has_value());
    CHECK_THAT(e.error().message, ContainsSubstring("--to analyze"));
}

TEST_CASE("shot history is recorded from the final edit", "[shots][stage]") {
    GapFixture f;
    CHECK(record_shot_history(f.paths, f.project).has_value());  // no edit plan yet: nothing recorded
    CHECK_FALSE(fs::exists(f.paths.shot_history_file()));

    models::EditPlan plan;
    plan.format = "panduan_keluarga";
    plan.target_duration_s = 60;
    models::PlanSection s;
    s.id = "spot";
    s.title = "Spot";
    s.chapter_title = "Spot";
    s.music_mood = "pantai_ceria";
    s.segments = {{"g1", models::SegmentKind::Clip, "a", 0.0, 16.0, "", std::nullopt, std::nullopt}};
    plan.sections = {s};
    REQUIRE(save_document(f.project_dir() / models::edit_plan_file("panduan_keluarga"), plan).has_value());
    REQUIRE(record_shot_history(f.paths, f.project).has_value());
    REQUIRE(record_shot_history(f.paths, f.project).has_value());  // replaced, not added twice
    auto history = load_document<models::ShotHistory>(f.paths.shot_history_file());
    REQUIRE(history.has_value());
    REQUIRE(history->videos.size() == 1);
    CHECK(history->videos[0].used_s.at("establishing") == 10.0);
    CHECK(history->videos[0].used_s.at("reaksi") == 6.0);
    CHECK(history->videos[0].required_total > 0);
}

TEST_CASE("Fase 8 prompts fill every placeholder and their answer schemas reject bad answers", "[shots][prompt]") {
    const auto& schemas = SchemaRegistry::builtin();
    const std::map<std::string, std::vector<std::string>> placeholders = {
        {"shot_plan",
         {"days", "destination", "trip_type", "members", "activities", "equipment", "location_notes", "theme",
          "subtypes", "best_time", "categories", "history", "template", "feedback"}},
        {"gap_report",
         {"destination", "days", "recorded_days", "next_day", "location_notes", "summary", "retake", "missing",
          "imbalance", "tomorrow", "tips", "feedback"}},
        {"shot_classify", {"theme", "scenes"}},
        {"shot_match", {"description", "category", "day", "candidates"}}};
    for (const auto& [name, keys] : placeholders) {
        INFO(name);
        std::map<std::string, std::string> values;
        for (const auto& k : keys) {
            values[k] = "x";
        }
        auto request = build_llm_request(name, name, values);
        REQUIRE(request.has_value());
        CHECK(request->prompt_version >= 1);
        CHECK_THAT(request->system, ContainsSubstring("JSON"));
        values.erase(keys.front());
        CHECK_FALSE(build_llm_request(name, name, values).has_value());
    }
    const auto valid = [&](std::string_view kind, const json& j) { return schemas.violations(kind, j)->empty(); };
    CHECK(valid("llm/shot_plan", plan_answer(json::array({{{"id", "h1-a"}, {"remove", true}}}),
                                             json::array({added_json(1, "detail", "bagus", "Kerang di pasir")}))));
    CHECK(valid("llm/shot_plan", plan_answer()));
    CHECK_FALSE(valid("llm/shot_plan", {{"changes", json::array()}}));
    CHECK_FALSE(valid("llm/shot_plan", plan_answer({}, json::array({added_json(1, "selfie", "bagus", "Kerang")}))));
    CHECK_FALSE(valid("llm/shot_plan", plan_answer({}, json::array({added_json(1, "detail", "wajib", "Kerang")}))));
    CHECK(valid("llm/gap_report", {{"summary", "Hari ini lancar sekali."}, {"suggestions", {"Rekam reaksi anak."}}}));
    CHECK_FALSE(valid("llm/gap_report", {{"summary", "Ok"}, {"suggestions", json::array()}}));
    CHECK(valid("llm/shot_classify", {{"items", json::array({{{"scene_id", "s1"}, {"category", "reaksi"}}})}}));
    CHECK_FALSE(valid("llm/shot_classify", {{"items", json::array({{{"scene_id", "s1"}}})}}));
    CHECK(valid("llm/shot_match", {{"scene_id", ""}, {"reason", "Tidak ada."}}));
    CHECK_FALSE(valid("llm/shot_match", {{"scene_id", "s1"}, {"reason", "Ok"}, {"extra", 1}}));
}
