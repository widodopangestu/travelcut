#include <spdlog/sinks/null_sink.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "stages/StageRunner.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

struct FakeStage final : IStage {
    std::string stage_name;
    bool complete = false;
    std::optional<Error> fail;
    int runs = 0;
    std::vector<bool> fresh_seen;
    std::stop_source* cancel_after = nullptr;

    explicit FakeStage(std::string n) : stage_name(std::move(n)) {}
    [[nodiscard]] std::string_view name() const override { return stage_name; }
    [[nodiscard]] bool is_complete(const StageContext& /*ctx*/) const override { return complete; }
    Result<void> run(StageContext& ctx) override {
        ++runs;
        fresh_seen.push_back(ctx.fresh);
        ctx.report(stage_name, 50.0, "setengah");
        if (cancel_after != nullptr) {
            cancel_after->request_stop();
        }
        if (fail) {
            return tl::unexpected(*fail);
        }
        complete = true;
        return {};
    }
};

struct Fixture {
    test::TempDir dir;
    Paths paths{dir.path()};
    Config config;
    std::shared_ptr<spdlog::logger> log =
        std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::null_sink_mt>());
    std::stop_source stop;
    std::vector<StageProgress> progress;
    std::vector<FakeStage*> stages;
    std::unique_ptr<StageRunner> runner;

    Fixture() {
        std::vector<std::unique_ptr<IStage>> owned;
        for (const char* n : {"ingest", "transcribe", "analyze"}) {
            auto stage = std::make_unique<FakeStage>(n);
            stages.push_back(stage.get());
            owned.push_back(std::move(stage));
        }
        runner = std::make_unique<StageRunner>(std::move(owned));
    }

    StageContext ctx() {
        return StageContext{
            paths, config, "p1", *log, [this](const StageProgress& p) { progress.push_back(p); }, stop.get_token()};
    }

    models::WorkLog worklog() {
        auto loaded = load_document<models::WorkLog>(paths.project_file("p1", "worklog.json"));
        REQUIRE(loaded.has_value());
        return *loaded;
    }
};

}  // namespace

TEST_CASE("runs all stages in order and records durations", "[stages]") {
    Fixture f;
    auto ctx = f.ctx();
    auto summary = f.runner->run(ctx, {});
    REQUIRE(summary.has_value());
    CHECK(summary->ran == std::vector<std::string>{"ingest", "transcribe", "analyze"});
    CHECK(f.runner->stage_names() == summary->ran);

    const auto log = f.worklog();
    REQUIRE(log.stage_runs.size() == 3);
    CHECK(log.stage_runs[0].stage == "ingest");
    CHECK(log.stage_runs[0].status == models::RunStatus::Ok);
    CHECK(log.stage_runs[0].duration_s >= 0.0);
    CHECK(f.progress.size() == 9);  // start, half, done per stage
    CHECK(f.progress.back().percent == 100.0);
}

TEST_CASE("completed stages are skipped unless from is given", "[stages]") {
    Fixture f;
    f.stages[0]->complete = true;
    f.stages[1]->complete = true;
    auto ctx = f.ctx();
    auto summary = f.runner->run(ctx, {});
    REQUIRE(summary.has_value());
    CHECK(summary->skipped == std::vector<std::string>{"ingest", "transcribe"});
    CHECK(summary->ran == std::vector<std::string>{"analyze"});

    summary = f.runner->run(ctx, RunOptions{"transcribe", std::nullopt});
    REQUIRE(summary.has_value());
    CHECK(summary->ran == std::vector<std::string>{"transcribe", "analyze"});
    CHECK(f.stages[0]->runs == 0);
}

// Regression: --from must redo the named stage from scratch (e.g. after editing the glossary),
// not resume its old results. Later stages run again but keep their own results.
TEST_CASE("only the from stage starts fresh", "[stages]") {
    Fixture f;
    auto ctx = f.ctx();
    REQUIRE(f.runner->run(ctx, {}).has_value());
    CHECK(f.stages[1]->fresh_seen == std::vector<bool>{false});
    REQUIRE(f.runner->run(ctx, RunOptions{"transcribe", std::nullopt}).has_value());
    CHECK(f.stages[1]->fresh_seen == std::vector<bool>{false, true});
    CHECK(f.stages[2]->fresh_seen == std::vector<bool>{false, false});
    CHECK_FALSE(ctx.fresh);
}

TEST_CASE("the to option stops after the given stage", "[stages]") {
    Fixture f;
    auto ctx = f.ctx();
    auto summary = f.runner->run(ctx, RunOptions{std::nullopt, "transcribe"});
    REQUIRE(summary.has_value());
    CHECK(summary->ran == std::vector<std::string>{"ingest", "transcribe"});
    CHECK(f.stages[2]->runs == 0);
}

TEST_CASE("invalid stage ranges are rejected with the choices", "[stages]") {
    Fixture f;
    auto ctx = f.ctx();
    auto r = f.runner->run(ctx, RunOptions{"render", std::nullopt});
    REQUIRE_FALSE(r);
    CHECK_THAT(r.error().message, ContainsSubstring("ingest, transcribe, analyze"));
    r = f.runner->run(ctx, RunOptions{std::nullopt, "nope"});
    REQUIRE_FALSE(r);
    r = f.runner->run(ctx, RunOptions{"analyze", "ingest"});
    REQUIRE_FALSE(r);
    CHECK_THAT(r.error().message, ContainsSubstring("--from"));
}

TEST_CASE("a failing stage stops the pipeline and is recorded", "[stages]") {
    Fixture f;
    f.stages[1]->fail = Error{ErrorCode::Process, "ffmpeg gagal", "exit 1"};
    auto ctx = f.ctx();
    auto r = f.runner->run(ctx, {});
    REQUIRE_FALSE(r);
    CHECK(r.error().message == "ffmpeg gagal");
    CHECK(f.stages[2]->runs == 0);
    const auto log = f.worklog();
    REQUIRE(log.stage_runs.size() == 2);
    CHECK(log.stage_runs[1].status == models::RunStatus::Failed);
}

TEST_CASE("cancellation is honoured between stages and recorded", "[stages]") {
    Fixture f;
    f.stages[0]->cancel_after = &f.stop;
    f.stages[0]->fail = Error{ErrorCode::Cancelled, "dibatalkan", ""};
    auto ctx = f.ctx();
    auto r = f.runner->run(ctx, {});
    REQUIRE_FALSE(r);
    CHECK(r.error().code == ErrorCode::Cancelled);
    CHECK(f.worklog().stage_runs.at(0).status == models::RunStatus::Cancelled);

    Fixture g;
    g.stop.request_stop();
    auto ctx2 = g.ctx();
    auto r2 = g.runner->run(ctx2, {});
    REQUIRE_FALSE(r2);
    CHECK(r2.error().code == ErrorCode::Cancelled);
    CHECK(g.stages[0]->runs == 0);
}

TEST_CASE("an unreadable worklog does not break the pipeline", "[stages]") {
    Fixture f;
    test::write_file(f.paths.project_file("p1", "worklog.json"), "rusak");
    auto ctx = f.ctx();
    CHECK(f.runner->run(ctx, {}).has_value());
}

TEST_CASE("a context without a progress callback is fine", "[stages]") {
    Fixture f;
    StageContext ctx{f.paths, f.config, "p1", *f.log, nullptr, f.stop.get_token()};
    CHECK(f.runner->run(ctx, {}).has_value());
}
