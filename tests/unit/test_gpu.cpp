#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <stop_token>
#include <thread>

#include <spdlog/sinks/null_sink.h>

#include "services/GpuScheduler.hpp"
#include "services/llm/OllamaClient.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

TEST_CASE("Ollama releases every loaded model with keep_alive 0", "[gpu][ollama]") {
    test::FakeHttpClient http;
    http.responses["http://ollama:11434/api/ps"] = {
        200, R"({"models":[{"name":"qwen2.5:7b","model":"qwen2.5:7b"},{"name":"qwen2.5vl:3b"}]})"};
    http.post_queue["http://ollama:11434/api/generate"] = {HttpResponse{200, "{}"}, HttpResponse{500, "x"}};
    OllamaClient client(http, "http://ollama:11434", std::chrono::seconds(5));
    auto released = client.release_models();
    REQUIRE(released.has_value());
    CHECK(*released == std::vector<std::string>{"qwen2.5:7b"});
    REQUIRE(http.posts.size() == 2);
    const auto body = nlohmann::json::parse(http.posts[0].second);
    CHECK(body["keep_alive"] == 0);
    CHECK(body["model"] == "qwen2.5:7b");
    CHECK(nlohmann::json::parse(http.posts[1].second)["model"] == "qwen2.5vl:3b");

    http.responses["http://ollama:11434/api/ps"] = {200, "bukan json"};
    CHECK(client.release_models().error().code == ErrorCode::Parse);
    http.responses["http://ollama:11434/api/ps"] = {404, ""};
    CHECK_FALSE(client.release_models().has_value());
    http.responses.clear();
    CHECK(client.release_models().error().code == ErrorCode::Network);
}

TEST_CASE("GPU jobs run one at a time and release models first", "[gpu]") {
    struct Counter final : IModelReleaser {
        int calls{0};
        bool fail{false};
        Result<std::vector<std::string>> release_models() override {
            ++calls;
            if (fail) {
                return make_error(ErrorCode::Network, "Ollama tidak jalan");
            }
            return std::vector<std::string>{"qwen2.5:7b"};
        }
    } releaser;
    spdlog::logger log("test", std::make_shared<spdlog::sinks::null_sink_mt>());
    GpuScheduler gpu(&releaser);
    {
        auto slot = gpu.acquire("render", log);
        REQUIRE(slot);
        CHECK(slot->owns_lock());
        CHECK(releaser.calls == 1);
    }
    releaser.fail = true;  // Ollama not running: not an error
    auto slot = gpu.acquire("transkripsi", log);
    REQUIRE(slot);
    CHECK(slot->owns_lock());
    CHECK(releaser.calls == 2);

    GpuScheduler without;
    slot->reset();
    CHECK(without.acquire("render", log)->owns_lock());
}

TEST_CASE("the GPU lock file keeps other processes waiting", "[gpu]") {
    tc::test::TempDir dir;
    const auto lock_file = dir.path() / "gpu.lock";
    spdlog::logger log("test", std::make_shared<spdlog::sinks::null_sink_mt>());
    GpuScheduler first(nullptr, lock_file);
    GpuScheduler other(nullptr, lock_file);  // stands in for another process: a separate open file
    auto slot = first.acquire("render", log);
    REQUIRE(slot);

    std::stop_source stop;
    std::jthread canceller([&stop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        stop.request_stop();
    });
    auto waiting = other.acquire("transkripsi", log, stop.get_token());
    REQUIRE_FALSE(waiting);
    CHECK(waiting.error().code == ErrorCode::Cancelled);

    slot->reset();
    auto next = other.acquire("transkripsi", log);
    REQUIRE(next);
    CHECK(next->shared.held());
}

TEST_CASE("file locks are exclusive and released on destruction", "[gpu]") {
    tc::test::TempDir dir;
    const auto file = dir.path() / "sub" / "x.lock";
    {
        auto a = FileLock::try_lock(file);
        REQUIRE(a);
        CHECK(a->held());
        auto b = FileLock::try_lock(file);
        REQUIRE_FALSE(b);
        CHECK(b.error().code == ErrorCode::Conflict);
        FileLock moved = std::move(*a);
        CHECK(moved.held());
        CHECK_FALSE(a->held());  // NOLINT(bugprone-use-after-move)
        FileLock assigned;
        assigned = std::move(moved);
        CHECK(assigned.held());
    }
    CHECK(FileLock::try_lock(file));
}
