// Fase 12: LLM routing, paste mode (ManualProvider) and name anonymisation.
#include <deque>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/JobManager.hpp"
#include "core/Anonymizer.hpp"
#include "core/Config.hpp"
#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "services/llm/LlmCall.hpp"
#include "services/llm/ManualProvider.hpp"
#include "services/llm/ManualTasks.hpp"
#include "stages/PlanStage.hpp"
#include "stages/StageRunner.hpp"
#include "support/StageFixture.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

const json kSchema = json::parse(R"({
  "type": "object",
  "required": ["title", "tags"],
  "properties": {
    "title": {"type": "string"},
    "tags": {"type": "array", "items": {"type": "string"}},
    "mood": {"type": "string", "enum": ["ceria", "tenang"]},
    "count": {"type": "integer", "minimum": 1},
    "score": {"type": "number"},
    "ok": {"type": "boolean"}
  }
})");

LlmRequest request(const std::string& user, const std::string& scope = "") {
    LlmRequest r;
    r.task = "youtube_metadata";
    r.prompt = "youtube_metadata";
    r.prompt_version = 2;
    r.system = "Kamu penulis judul.";
    r.user = user;
    r.schema = kSchema;
    r.scope = scope;
    return r;
}

// Answers like a local model and counts the calls.
class CountingLlm final : public ILlmProvider {
public:
    explicit CountingLlm(int& calls, json answer = {{"title", "Lokal"}, {"tags", json::array()}})
        : calls_(calls), answer_(std::move(answer)) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& r, std::stop_token /*stop*/) override {
        ++calls_;
        return LlmResponse{answer_, {"ollama", "palsu", r.prompt, r.prompt_version}};
    }

private:
    int& calls_;
    json answer_;
};

Anonymizer family() {
    Glossary g;
    g.family = {{"Rara", "Kakak", {"Kak Rara"}}, {"Bimo", "Adik", {}}, {"Sari", "Anak", {}}, {"Dewi", "Anak", {}}};
    const std::vector<models::FamilyMember> members = {{"Budi", "Ayah", 40}, {"rara", "Anak sulung", 9}};
    return Anonymizer::from(&g, &members);
}

struct ManualFixture : test::StageFixture {
    int fallback_calls{0};

    ManualProvider provider(Anonymizer anonymizer = family()) {
        return ManualProvider(paths, project, std::move(anonymizer), [this]() -> Result<std::unique_ptr<ILlmProvider>> {
            return std::unique_ptr<ILlmProvider>(std::make_unique<CountingLlm>(fallback_calls));
        });
    }
    [[nodiscard]] fs::path dir() const { return project_dir() / "manual"; }
};

}  // namespace

// ---------------------------------------------------------------- anonymisation

TEST_CASE("names become unique roles and come back in the answer", "[llm][manual]") {
    const auto a = family();
    REQUIRE(a.people().size() == 5);  // "rara" from the brief is the glossary's Rara
    CHECK(a.people()[0].role == "Kakak");
    CHECK(a.people()[2].role == "Anak 1");
    CHECK(a.people()[3].role == "Anak 2");
    CHECK(a.people()[4].name == "Budi");

    const std::string text = "Kak Rara dan RARA berenang, Bimo tertawa. Sari, Dewi, dan Budi makan. Raras bukan Rara.";
    const auto hidden = a.hide(text);
    CHECK(hidden == "Kakak dan Kakak berenang, Adik tertawa. Anak 1, Anak 2, dan Ayah makan. Raras bukan Kakak.");
    CHECK(a.reveal(std::string_view("Kakak, Adik, Anak 2, Ayah; kakak beradik")) ==
          "Rara, Bimo, Dewi, Budi; kakak beradik");

    const json answer = {{"title", "Kakak dan Adik di Pantai"},
                         {"tags", {"Anak 1", "pantai"}},
                         {"Kakak", 3},
                         {"nested", {{"x", {"Ayah memancing"}}}}};
    const auto revealed = a.reveal(answer);
    CHECK(revealed["title"] == "Rara dan Bimo di Pantai");
    CHECK(revealed["tags"] == json({"Sari", "pantai"}));
    CHECK(revealed["Kakak"] == 3);  // keys and numbers stay
    CHECK(revealed["nested"]["x"][0] == "Budi memancing");

    // UTF-8 letters around a name are part of the word.
    const Anonymizer one({{"Ani", "Ibu", {"Ani"}}});
    CHECK(one.hide("Ani, Anié, éAni, Ani.") == "Ibu, Anié, éAni, Ibu.");
    CHECK(Anonymizer().hide("Rara") == "Rara");
    CHECK(Anonymizer::from(nullptr, nullptr).empty());
    const std::vector<models::FamilyMember> blank = {{"  ", "Ayah", std::nullopt}, {"Tono", "", std::nullopt}};
    const auto from_brief = Anonymizer::from(nullptr, &blank);
    REQUIRE(from_brief.people().size() == 1);
    CHECK(from_brief.people()[0].role == "Anggota");
}

// ---------------------------------------------------------------- manual provider

TEST_CASE("paste mode writes a package, waits, then uses the pasted answer", "[llm][manual]") {
    ManualFixture f;
    auto provider = f.provider();
    CHECK(provider.id() == "manual");
    CHECK_FALSE(provider.supports_images());
    const auto req = request("Video Rara dan Bimo di pantai.", "panduan_keluarga");

    auto first = provider.complete_json(req, {});
    REQUIRE_FALSE(first);
    CHECK(first.error().code == ErrorCode::AwaitingAnswer);
    CHECK_THAT(first.error().message, ContainsSubstring("youtube_metadata-panduan_keluarga"));
    CHECK_THAT(first.error().message, ContainsSubstring("travelcut answer trip"));
    const std::string key = "youtube_metadata-panduan_keluarga";
    const auto package = read_text_file(f.dir() / (key + ".prompt.md"));
    REQUIRE(package);
    CHECK_THAT(*package, ContainsSubstring("Video Kakak dan Adik di pantai."));
    CHECK_THAT(*package, ContainsSubstring("Kamu penulis judul."));
    CHECK_THAT(*package, ContainsSubstring("## Format jawaban"));  // from prompts/manual_package.md
    CHECK_THAT(*package, ContainsSubstring("tulis peran itu apa\nadanya di jawaban"));
    CHECK(package->find("{{") == std::string::npos);
    CHECK_THAT(*package, ContainsSubstring("\"mood\": \"ceria\""));  // example answer
    CHECK(package->find("Rara") == std::string::npos);
    CHECK(package->find("Bimo") == std::string::npos);
    auto meta = read_json_file(f.dir() / (key + ".request.json"));
    REQUIRE(meta);
    CHECK((*meta)["task"] == "youtube_metadata");
    CHECK((*meta)["prompt_version"] == 2);
    CHECK(meta->dump().find("Rara") == std::string::npos);  // names never stored in the package files
    CHECK(read_json_file(f.dir() / (key + ".schema.json")).value() == kSchema);

    auto tasks = list_manual_tasks(f.paths, f.project);
    REQUIRE(tasks.size() == 1);
    CHECK(tasks[0].task == key);
    CHECK(tasks[0].state == ManualTaskState::Waiting);
    CHECK(tasks[0].prompt == "youtube_metadata");

    // Asking again before an answer: still waiting, same package.
    CHECK(provider.complete_json(req, {}).error().code == ErrorCode::AwaitingAnswer);

    auto saved = save_manual_answer(f.paths, f.project, key,
                                    "Tentu!\n```json\n{\"title\": \"Kakak dan Adik Main Ombak\", \"tags\": "
                                    "[\"Kakak\"]}\n```\nSemoga cocok.");
    REQUIRE(saved);
    CHECK(list_manual_tasks(f.paths, f.project)[0].state == ManualTaskState::Answered);
    auto answer = provider.complete_json(req, {});
    REQUIRE(answer);
    CHECK(answer->value["title"] == "Rara dan Bimo Main Ombak");
    CHECK(answer->value["tags"] == json({"Rara"}));
    CHECK(answer->generated_by.provider == "manual");
    CHECK(answer->generated_by.prompt == "youtube_metadata");
    CHECK(f.fallback_calls == 0);

    // A different request (e.g. a repair round) waits again; the first answer is kept for its request.
    CHECK(tasks[0].problems.empty());
    auto fix = request("Video Rara dan Bimo di pantai.\nPerbaiki judulnya.", "panduan_keluarga");
    fix.problems = "- Judul tentang Rara terlalu panjang.\n";
    auto repair = provider.complete_json(fix, {});
    CHECK(repair.error().code == ErrorCode::AwaitingAnswer);
    CHECK_THAT(repair.error().message, ContainsSubstring("Menunggu perbaikan jawaban Claude"));
    CHECK(list_manual_tasks(f.paths, f.project)[0].problems == "- Judul tentang Kakak terlalu panjang.\n");
    CHECK(to_json(list_manual_tasks(f.paths, f.project)[0])["problems"] == "- Judul tentang Kakak terlalu panjang.\n");
    CHECK_FALSE(fs::exists(f.dir() / (key + ".answer.json")));
    CHECK(list_manual_tasks(f.paths, f.project)[0].state == ManualTaskState::Waiting);
    CHECK(provider.complete_json(req, {}).value().value["title"] == "Rara dan Bimo Main Ombak");
}

TEST_CASE("paste mode: skip uses the local model, pictures are refused", "[llm][manual]") {
    ManualFixture f;
    auto provider = f.provider(Anonymizer());
    auto req = request("Data", "");
    req.system.clear();
    CHECK(provider.complete_json(req, {}).error().code == ErrorCode::AwaitingAnswer);
    auto package = read_text_file(f.dir() / "youtube_metadata.prompt.md");
    REQUIRE(package);
    CHECK(package->rfind("Data\n\n## Format jawaban", 0) == 0);  // no system part: the data comes first

    REQUIRE(skip_manual_task(f.paths, f.project, "youtube_metadata"));
    auto local = provider.complete_json(req, {});
    REQUIRE(local);
    CHECK(local->value["title"] == "Lokal");
    CHECK(local->generated_by.provider == "ollama");
    CHECK(f.fallback_calls == 1);
    CHECK(list_manual_tasks(f.paths, f.project)[0].state == ManualTaskState::Skipped);

    REQUIRE(reopen_manual_task(f.paths, f.project, "youtube_metadata"));
    CHECK(provider.complete_json(req, {}).error().code == ErrorCode::AwaitingAnswer);
    CHECK(reopen_manual_task(f.paths, f.project, "tidak_ada").error().code == ErrorCode::NotFound);
    CHECK(reopen_manual_task(f.paths, f.project, "-x").error().code == ErrorCode::InvalidArgument);

    auto with_image = req;
    with_image.images_base64 = {"AAAA"};
    auto refused = provider.complete_json(with_image, {});
    CHECK(refused.error().code == ErrorCode::Validation);
    CHECK_THAT(refused.error().message, ContainsSubstring("gambar"));

    ManualProvider no_fallback(f.paths, f.project, Anonymizer(), {});
    REQUIRE(skip_manual_task(f.paths, f.project, "youtube_metadata"));
    CHECK_THAT(no_fallback.complete_json(req, {}).error().message, ContainsSubstring("llm.fallback"));
}

TEST_CASE("paste mode helpers: task keys, hashes and example answers", "[llm][manual]") {
    CHECK(manual_task_key(request("x", "Shorts 1/Ä")) == "youtube_metadata-shorts-1---");
    CHECK(manual_task_key(request("x")) == "youtube_metadata");
    CHECK(manual_request_hash(request("a")) == manual_request_hash(request("a")));
    CHECK(manual_request_hash(request("a")) != manual_request_hash(request("b")));
    CHECK(manual_request_hash(request("a")).size() == 16);

    const auto example = schema_example(kSchema);
    CHECK(example ==
          json{{"title", "…"}, {"tags", {"…"}}, {"mood", "ceria"}, {"count", 1}, {"score", 0.0}, {"ok", false}});
    CHECK(schema_example(json::parse(R"({"type": ["null", "string"]})")).is_null());
    CHECK(schema_example(json::parse(R"({"const": 5})")) == 5);
    CHECK(schema_example(json::parse(R"({"items": {"type": "integer"}})")) == json::array({0}));
    CHECK(schema_example(json::parse(R"({"properties": {}})")) == json::object());
    CHECK(schema_example("x").is_null());

    // A self-referencing shape stops at a fixed depth.
    json deep = {{"type", "array"}};
    json* at = &deep;
    for (int i = 0; i < 10; ++i) {
        (*at)["items"] = {{"type", "array"}};
        at = &(*at)["items"];
    }
    CHECK(schema_example(deep).dump().size() < 40);

    CHECK(validate_task_name("story_plan-shorts-1"));
    CHECK_FALSE(validate_task_name("-x"));
    CHECK_FALSE(validate_task_name("a/b"));
}

TEST_CASE("the terminal says whether Claude is asked first or has to repair", "[llm][manual]") {
    ManualTask task;
    task.task = "story_plan-uji";
    const auto first = waiting_instructions("trip", task, "/m/story_plan-uji.prompt.md");
    CHECK_THAT(first, ContainsSubstring("Menunggu jawaban Claude untuk tugas story_plan-uji."));
    CHECK_THAT(first, ContainsSubstring("travelcut answer trip story_plan-uji --prompt"));
    CHECK_THAT(first, ContainsSubstring("/m/story_plan-uji.prompt.md"));
    CHECK(first.find("diperbaiki") == std::string::npos);

    task.problems = "- Total durasi 137.8 dtk.\n- Bagian \"kuliner\" terlalu panjang.";
    const auto repair = waiting_instructions("trip", task, "/m/story_plan-uji.prompt.md");
    CHECK_THAT(repair, ContainsSubstring("sudah terbaca, tetapi perlu diperbaiki"));
    CHECK_THAT(repair, ContainsSubstring("- Total durasi 137.8 dtk.\n- Bagian \"kuliner\" terlalu panjang.\n"));
    CHECK_THAT(repair, ContainsSubstring("Paket prompt BARU"));
    CHECK_THAT(repair, ContainsSubstring("travelcut run trip"));
}

TEST_CASE("request_json passes a waiting task through without retrying", "[llm][manual]") {
    ManualFixture f;
    auto provider = f.provider();
    auto result = request_json(provider, request("Data"), {});
    REQUIRE_FALSE(result);
    CHECK(result.error().code == ErrorCode::AwaitingAnswer);
}

// ---------------------------------------------------------------- router & config

TEST_CASE("the router sends premium tasks to paste mode, the fallback, or refuses", "[llm][router]") {
    test::StageFixture f;
    test::FakeHttpClient http;
    Config config;
    config.llm.fallback = "ollama:qwen2.5:7b";
    config.llm.routing = {
        {"vision_keyframe", "ollama:qwen2.5vl:7b"}, {"clip_summary", "ollama:qwen2.5:3b"}, {"story_plan", "premium"}};

    SECTION("manual with a project") {
        LlmRouter router(config, http, ManualContext{&f.paths, f.project});
        auto story = router.for_task("story_plan");
        REQUIRE(story);
        CHECK((*story)->id() == "manual");
        CHECK(router.provider_for("story_plan") == "manual");
        CHECK(router.provider_for("clip_summary") == "ollama:qwen2.5:3b");
        CHECK(router.provider_for("tidak_ada").empty());
        auto local = router.for_task("clip_summary");
        REQUIRE(local);
        CHECK((*local)->id() == "ollama:qwen2.5:3b");
    }
    SECTION("manual without a project uses the fallback") {
        LlmRouter router(config, http);
        CHECK(router.for_task("story_plan").value()->id() == "ollama:qwen2.5:7b");
        CHECK(router.provider_for("story_plan") == "ollama:qwen2.5:7b");
    }
    SECTION("none") {
        config.llm.premium_provider = "none";
        LlmRouter router(config, http, ManualContext{&f.paths, f.project});
        CHECK(router.for_task("story_plan").value()->id() == "ollama:qwen2.5:7b");
    }
    SECTION("reserved providers are not there yet") {
        for (const char* name : {"claude_code", "anthropic_api"}) {
            config.llm.premium_provider = name;
            LlmRouter router(config, http, ManualContext{&f.paths, f.project});
            auto refused = router.for_task("story_plan");
            REQUIRE_FALSE(refused);
            CHECK(refused.error().code == ErrorCode::Unsupported);
            CHECK_THAT(refused.error().message, ContainsSubstring("belum tersedia"));
        }
        config.llm.premium_provider = "lain";
        LlmRouter router(config, http);
        CHECK(router.for_task("story_plan").error().code == ErrorCode::Validation);
    }
    SECTION("a bad fallback is reported when it is needed") {
        config.llm.premium_provider = "none";
        config.llm.fallback = "gpt";
        LlmRouter router(config, http);
        CHECK_THAT(router.for_task("story_plan").error().message, ContainsSubstring("llm.fallback"));
    }
    SECTION("pictures never go to premium") {
        config.llm.routing["vision_keyframe"] = "premium";
        LlmRouter router(config, http, ManualContext{&f.paths, f.project});
        CHECK_THAT(router.for_task("vision_keyframe").error().message, ContainsSubstring("gambar"));
    }
}

TEST_CASE("the router hides names from the glossary and the brief", "[llm][router]") {
    test::StageFixture f;
    test::write_file(f.paths.glossary_file(), "schema_version: 1\nfamily:\n  - name: Rara\n    role: Kakak\n");
    models::Brief brief;
    brief.destination = "Pantai Contoh";
    brief.start_date = "2026-07-01";
    brief.days = 2;
    brief.members = {{"Bimo", "Adik", 5}};
    REQUIRE(save_document(f.project_dir() / "brief.json", brief));
    test::FakeHttpClient http;
    Config config;
    config.llm.fallback = "ollama:qwen2.5:7b";
    config.llm.routing = {{"youtube_metadata", "premium"}};
    LlmRouter router(config, http, ManualContext{&f.paths, f.project});
    auto provider = router.for_task("youtube_metadata");
    REQUIRE(provider);
    CHECK((*provider)->complete_json(request("Rara dan Bimo"), {}).error().code == ErrorCode::AwaitingAnswer);
    CHECK_THAT(read_text_file(f.project_dir() / "manual" / "youtube_metadata.prompt.md").value(),
               ContainsSubstring("Kakak dan Adik"));

    config.llm.anonymize_names = false;
    LlmRouter plain(config, http, ManualContext{&f.paths, f.project});
    auto open = plain.for_task("youtube_metadata");
    REQUIRE(open);
    CHECK((*open)->complete_json(request("Rara dan Bimo lagi"), {}).error().code == ErrorCode::AwaitingAnswer);
    CHECK_THAT(read_text_file(f.project_dir() / "manual" / "youtube_metadata.prompt.md").value(),
               ContainsSubstring("Rara dan Bimo lagi"));
}

TEST_CASE("config: tasks that send pictures cannot be premium", "[config][llm]") {
    LlmConfig llm;
    llm.fallback = "ollama:qwen2.5:7b";
    llm.routing = {{"vision_keyframe", "ollama:qwen2.5vl:7b"}, {"story_plan", "premium"}};
    CHECK(validate_llm_config(llm));
    llm.routing["vision_keyframe"] = "premium";
    auto refused = validate_llm_config(llm);
    REQUIRE_FALSE(refused);
    CHECK_THAT(refused.error().message, ContainsSubstring("llm.routing.vision_keyframe"));
    llm.routing["vision_keyframe"] = "gpt-4o";
    CHECK_THAT(validate_llm_config(llm).error().message, ContainsSubstring("tidak dikenal"));
    llm.routing["vision_keyframe"] = "ollama:qwen2.5vl:7b";
    llm.fallback = "premium";
    CHECK_THAT(validate_llm_config(llm).error().message, ContainsSubstring("llm.fallback"));

    test::TempDir dir;
    const auto file = dir.path() / "config.yaml";
    test::write_file(file, "llm:\n  routing:\n    vision_keyframe: premium\n");
    auto loaded = load_config(file);
    REQUIRE_FALSE(loaded);
    CHECK_THAT(loaded.error().message, ContainsSubstring("config.yaml: llm.routing.vision_keyframe"));
}

// ---------------------------------------------------------------- pipeline

namespace {

json moment_pick(const std::string& moment, double start, double end) {
    return {{"moment", moment}, {"start_s", start}, {"end_s", end}, {"reason", "momen bagus"}};
}

json plan_answer(const std::string& title, bool long_enough) {
    const auto section = [](const std::string& id, const std::string& chapter, json moments) {
        return json{{"id", id}, {"chapter_title", chapter}, {"music_mood", "hangat_keluarga"}, {"moments", moments}};
    };
    return {{"sections",
             {section("hook", "Pembuka", {moment_pick("m1", 0, 4)}),
              section("spot", title,
                      long_enough ? json{moment_pick("m1", 4, 40), moment_pick("m3", 0, 12)}
                                  : json{moment_pick("m1", 4, 22)}),
              section("penutup", "Penutup", {moment_pick("m5", 0, 20)})}}};
}

class SummaryLlm final : public ILlmProvider {
public:
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return false; }
    Result<LlmResponse> complete_json(const LlmRequest& r, std::stop_token /*stop*/) override {
        return LlmResponse{{{"summary", "Rara bermain ombak."},
                            {"suggested_section", "spot"},
                            {"highlights", json::array({{{"start_s", 1.0}, {"end_s", 5.0}, {"why", "tawa"}}})}},
                           {"ollama", "palsu", r.prompt, r.prompt_version}};
    }
};

struct PastePlanFixture : test::StageFixture {
    PastePlanFixture() {
        models::ClipList clips;
        for (const char* id : {"a", "b", "c"}) {
            models::Clip c;
            c.id = id;
            c.source_path = (footage / (std::string(id) + ".mp4")).string();
            c.duration_s = 40.0;
            clips.clips.push_back(c);
        }
        REQUIRE(save_document(project_dir() / "clips.json", clips));
        test::write_file(paths.glossary_file(), "schema_version: 1\nfamily:\n  - name: Rara\n    role: Kakak\n");
        config.llm.fallback = "ollama:qwen2.5:7b";
        config.llm.routing = {{"clip_summary", "ollama:palsu"}, {"story_plan", "premium"}};
    }

    Result<void> run() {
        test::FakeHttpClient http;
        LlmRouter router(config, http, ManualContext{&paths, project});
        PlanStage stage([&router](std::string_view task) -> Result<std::unique_ptr<ILlmProvider>> {
            if (task == "clip_summary") {
                return std::unique_ptr<ILlmProvider>(std::make_unique<SummaryLlm>());
            }
            return router.for_task(task);
        });
        auto c = ctx();
        return stage.run(c);
    }

    Result<json> paste(const json& answer) {
        return save_manual_answer(paths, project, "story_plan-panduan_keluarga", "```json\n" + answer.dump() + "\n```");
    }
};

}  // namespace

TEST_CASE("the edit plan is made through a pasted answer, repairs included", "[llm][manual][plan]") {
    PastePlanFixture f;
    auto waiting = f.run();
    REQUIRE_FALSE(waiting);
    CHECK(waiting.error().code == ErrorCode::AwaitingAnswer);
    const auto package = f.project_dir() / "manual" / "story_plan-panduan_keluarga.prompt.md";
    auto text = read_text_file(package);
    REQUIRE(text);
    CHECK_THAT(*text, ContainsSubstring("Kakak bermain ombak."));
    CHECK(text->find("Rara") == std::string::npos);
    CHECK_FALSE(fs::exists(f.project_dir() / models::edit_plan_file("panduan_keluarga", false)));

    // Too short: the stage asks Claude for a repair (a second package), the first answer stays.
    REQUIRE(f.paste(plan_answer("Kakak di ombak", false)));
    auto repair = f.run();
    REQUIRE_FALSE(repair);
    CHECK(repair.error().code == ErrorCode::AwaitingAnswer);
    CHECK_THAT(read_text_file(package).value(), ContainsSubstring("Masalah yang harus diperbaiki"));
    // Regression: the user saw the same "waiting" message again and thought the answer was not read.
    const auto task = list_manual_tasks(f.paths, f.project).at(0);
    CHECK_THAT(task.problems, ContainsSubstring("- Total durasi"));
    CHECK_THAT(read_text_file(package).value(), ContainsSubstring(task.problems));

    REQUIRE(f.paste(plan_answer("Kakak di ombak", true)));
    auto done = f.run();
    INFO((done ? std::string() : done.error().message + "\n" + done.error().detail));
    REQUIRE(done);
    auto plan = load_document<models::EditPlan>(f.project_dir() / models::edit_plan_file("panduan_keluarga", false));
    REQUIRE(plan);
    CHECK(plan->sections[1].chapter_title == "Rara di ombak");  // the name is back
    REQUIRE(plan->generated_by);
    CHECK(plan->generated_by->provider == "manual");
    std::size_t answers = 0;
    for ([[maybe_unused]] const auto& e : fs::directory_iterator(f.project_dir() / "manual" / "answers")) {
        ++answers;
    }
    CHECK(answers == 2);
}

TEST_CASE("a waiting stage is recorded as waiting, and its job continues after the answer", "[llm][manual][jobs]") {
    test::StageFixture f;
    class WaitingStage final : public IStage {
    public:
        [[nodiscard]] std::string_view name() const override { return "plan"; }
        [[nodiscard]] bool is_complete(const StageContext& /*ctx*/) const override { return false; }
        Result<void> run(StageContext& /*ctx*/) override {
            return make_error(ErrorCode::AwaitingAnswer, "Menunggu jawaban Claude untuk tugas story_plan.");
        }
    };
    std::vector<std::unique_ptr<IStage>> stages;
    stages.push_back(std::make_unique<WaitingStage>());
    StageRunner runner(std::move(stages));
    auto ctx = f.ctx();
    CHECK(runner.run(ctx, {}).error().code == ErrorCode::AwaitingAnswer);
    auto log = load_document<models::WorkLog>(f.project_dir() / "worklog.json");
    REQUIRE(log);
    REQUIRE_FALSE(log->stage_runs.empty());
    CHECK(log->stage_runs.back().status == models::RunStatus::Waiting);

    std::atomic<int> runs{0};
    JobManager jobs(
        f.paths, [&runs](const models::Job&, const ProgressCallback&, const std::stop_token&) -> Result<void> {
            if (++runs == 1) {
                return make_error(ErrorCode::AwaitingAnswer, "Menunggu jawaban Claude untuk tugas story_plan.");
            }
            return {};
        });
    jobs.start();
    CHECK(jobs.resume_waiting(f.project).error().code == ErrorCode::NotFound);
    models::Job request;
    request.project = f.project;
    request.stage = "semua";
    auto job = jobs.submit(request);
    REQUIRE(job);
    REQUIRE(jobs.wait_idle(5s));
    auto waiting = jobs.find(job->id);
    REQUIRE(waiting);
    CHECK(waiting->status == models::JobStatus::Waiting);
    CHECK_THAT(waiting->message, ContainsSubstring("Menunggu jawaban Claude"));
    CHECK_FALSE(jobs.active_for(f.project));  // other work may run meanwhile

    auto resumed = jobs.resume_waiting(f.project);
    REQUIRE(resumed);
    CHECK(resumed->id == job->id);
    REQUIRE(jobs.wait_idle(5s));
    CHECK(jobs.find(job->id)->status == models::JobStatus::Done);
    CHECK(runs == 2);
    auto saved = load_document<models::JobList>(f.project_dir() / "jobs.json");
    REQUIRE(saved);
    CHECK(saved->jobs[0].status == models::JobStatus::Done);
}
