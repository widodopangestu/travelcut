#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Config.hpp"
#include "services/HttpClient.hpp"
#include "services/llm/LlmCall.hpp"
#include "services/llm/OllamaClient.hpp"
#include "services/llm/OllamaProvider.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;

namespace {

constexpr const char* kUrl = "http://127.0.0.1:11434/api/chat";

HttpResponse answer(const json& content) {
    return HttpResponse{200,
                        json{{"model", "m"}, {"message", {{"role", "assistant"}, {"content", content.dump()}}}}.dump()};
}

HttpResponse raw_answer(const std::string& content) {
    return HttpResponse{200, json{{"message", {{"role", "assistant"}, {"content", content}}}}.dump()};
}

json valid_scene() {
    return {{"description", "Dua anak bermain pasir di tepi pantai."},
            {"category", "reaksi"},
            {"scores", {{"beauty", 7}, {"family", 9}, {"moment", 8}}}};
}

struct Ollama {
    test::FakeHttpClient http;
    OllamaClient client{http, "http://127.0.0.1:11434/", std::chrono::seconds(5)};
};

LlmRequest scene_request() {
    auto request = build_llm_request("vision_keyframe", "describe_keyframe",
                                     {{"clip_duration", "10.0"},
                                      {"scene_start", "0.0"},
                                      {"scene_end", "5.0"},
                                      {"theme", "pantai"},
                                      {"orientation", "mendatar"},
                                      {"speech", "wah ombaknya besar"}});
    REQUIRE(request.has_value());
    return *request;
}

}  // namespace

TEST_CASE("chat body uses /api/chat without streaming and passes the schema as format", "[ollama]") {
    OllamaChatRequest r;
    r.model = "qwen2.5vl:3b";
    r.system = "sys";
    r.user = "usr";
    r.images_base64 = {"AAAA"};
    r.format = json{{"type", "object"}};
    const auto body = OllamaClient::chat_body(r);
    CHECK(body["model"] == "qwen2.5vl:3b");
    CHECK(body["stream"] == false);
    CHECK(body["format"]["type"] == "object");
    REQUIRE(body["messages"].size() == 2);
    CHECK(body["messages"][0]["role"] == "system");
    CHECK(body["messages"][1]["images"][0] == "AAAA");
    r.system.clear();
    r.images_base64.clear();
    r.format = nullptr;
    const auto plain = OllamaClient::chat_body(r);
    CHECK(plain["messages"].size() == 1);
    CHECK_FALSE(plain["messages"][0].contains("images"));
    CHECK_FALSE(plain.contains("format"));
}

TEST_CASE("Ollama client turns failures into actionable Indonesian messages", "[ollama]") {
    Ollama o;
    OllamaChatRequest r;
    r.model = "qwen2.5vl:3b";

    auto down = o.client.chat(r, {});
    REQUIRE_FALSE(down.has_value());
    CHECK(down.error().code == ErrorCode::Network);
    CHECK_THAT(down.error().message, ContainsSubstring("travelcut doctor"));
    CHECK_THAT(down.error().message, ContainsSubstring("ollama.url"));

    o.http.post_queue[kUrl] = {HttpResponse{404, R"({"error":"model 'qwen2.5vl:3b' not found"})"},
                               HttpResponse{500, "boom"}, HttpResponse{200, "bukan json"},
                               make_error(ErrorCode::Timeout, "timeout")};
    auto missing = o.client.chat(r, {});
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == ErrorCode::NotFound);
    CHECK_THAT(missing.error().message, ContainsSubstring("ollama pull qwen2.5vl:3b"));
    auto failed = o.client.chat(r, {});
    REQUIRE_FALSE(failed.has_value());
    CHECK_THAT(failed.error().message, ContainsSubstring("HTTP 500"));
    auto garbage = o.client.chat(r, {});
    REQUIRE_FALSE(garbage.has_value());
    CHECK(garbage.error().code == ErrorCode::Parse);
    auto slow = o.client.chat(r, {});
    REQUIRE_FALSE(slow.has_value());
    CHECK(slow.error().code == ErrorCode::Timeout);
    CHECK_THAT(slow.error().message, ContainsSubstring("ollama.timeout_s"));

    std::stop_source stop;
    stop.request_stop();
    auto cancelled = o.client.chat(r, stop.get_token());
    REQUIRE_FALSE(cancelled.has_value());
    CHECK(cancelled.error().code == ErrorCode::Cancelled);
}

TEST_CASE("request_json returns a valid answer with prompt and model recorded", "[ollama][llm]") {
    Ollama o;
    o.http.post_queue[kUrl] = {answer(valid_scene())};
    OllamaProvider provider(o.client, "qwen2.5vl:3b", true);
    auto request = scene_request();
    request.images_base64 = {"AAAA"};
    auto response = request_json(provider, request, {});
    REQUIRE(response.has_value());
    CHECK(response->value["category"] == "reaksi");
    CHECK(response->generated_by.provider == "ollama");
    CHECK(response->generated_by.model == "qwen2.5vl:3b");
    CHECK(response->generated_by.prompt == "describe_keyframe");
    CHECK(response->generated_by.prompt_version >= 1);
    REQUIRE(o.http.posts.size() == 1);
    const auto body = json::parse(o.http.posts[0].second);
    CHECK(body["format"]["required"].size() == 3);
    CHECK_FALSE(body["format"].contains("$schema"));
    CHECK_THAT(body["messages"][1]["content"].get<std::string>(), ContainsSubstring("wah ombaknya besar"));
    CHECK_THAT(body["messages"][1]["content"].get<std::string>(), ContainsSubstring("pantai"));
}

TEST_CASE("request_json retries invalid answers with the problem explained", "[ollama][llm]") {
    Ollama o;
    auto wrong = valid_scene();
    wrong["category"] = "selfie";
    o.http.post_queue[kUrl] = {raw_answer("maaf, saya tidak bisa"), answer(wrong), answer(valid_scene())};
    OllamaProvider provider(o.client, "qwen2.5vl:3b", true);
    auto response = request_json(provider, scene_request(), {});
    REQUIRE(response.has_value());
    REQUIRE(o.http.posts.size() == 3);
    const auto second = json::parse(o.http.posts[1].second)["messages"][1]["content"].get<std::string>();
    CHECK_THAT(second, ContainsSubstring("bukan JSON"));
    const auto third = json::parse(o.http.posts[2].second)["messages"][1]["content"].get<std::string>();
    CHECK_THAT(third, ContainsSubstring("/category"));
    CHECK_THAT(third, !ContainsSubstring("bukan JSON"));  // only the latest problem is appended
}

TEST_CASE("request_json gives up after three invalid answers", "[ollama][llm]") {
    Ollama o;
    o.http.post_queue[kUrl] = {answer(json::object()), answer(json::object()), answer(json::object()),
                               answer(valid_scene())};
    OllamaProvider provider(o.client, "qwen2.5vl:3b", true);
    auto response = request_json(provider, scene_request(), {});
    REQUIRE_FALSE(response.has_value());
    CHECK(response.error().code == ErrorCode::Validation);
    CHECK_THAT(response.error().message, ContainsSubstring("3 kali"));
    CHECK(o.http.posts.size() == 3);
}

TEST_CASE("request_json does not retry when Ollama is unreachable", "[ollama][llm]") {
    Ollama o;
    OllamaProvider provider(o.client, "qwen2.5vl:3b", true);
    auto response = request_json(provider, scene_request(), {});
    REQUIRE_FALSE(response.has_value());
    CHECK(response.error().code == ErrorCode::Network);
    CHECK(o.http.posts.size() == 1);
}

TEST_CASE("request_json refuses images for a text-only model", "[ollama][llm]") {
    Ollama o;
    OllamaProvider provider(o.client, "qwen2.5:7b", false);
    auto request = scene_request();
    request.images_base64 = {"AAAA"};
    auto response = request_json(provider, request, {});
    REQUIRE_FALSE(response.has_value());
    CHECK_THAT(response.error().message, ContainsSubstring("llm.routing.vision_keyframe"));
    CHECK(o.http.posts.empty());
}

TEST_CASE("LlmProviders routes tasks from config", "[ollama][llm]") {
    test::FakeHttpClient http;
    Config config;
    config.llm.fallback = "ollama:qwen2.5:7b";
    config.llm.routing = {
        {"vision_keyframe", "ollama:qwen2.5vl:3b"}, {"story_plan", "premium"}, {"clip_summary", "openai:gpt"}};
    LlmProviders providers(config, http);
    auto vision = providers.for_task("vision_keyframe");
    REQUIRE(vision.has_value());
    CHECK((*vision)->id() == "ollama:qwen2.5vl:3b");
    CHECK((*vision)->supports_images());
    auto premium = providers.for_task("story_plan");
    REQUIRE(premium.has_value());
    CHECK((*premium)->id() == "ollama:qwen2.5:7b");
    CHECK_FALSE((*premium)->supports_images());
    auto unknown = providers.for_task("clip_summary");
    REQUIRE_FALSE(unknown.has_value());
    CHECK_THAT(unknown.error().message, ContainsSubstring("ollama:qwen2.5:7b"));
    auto missing = providers.for_task("music_tagging");
    REQUIRE_FALSE(missing.has_value());
    CHECK_THAT(missing.error().message, ContainsSubstring("llm.routing.music_tagging"));
}

// Regression (Fase 7B): a wrong Ollama address whose connection hangs (dead LAN IP, firewall,
// WSL2 mirrored networking) waited for the whole request timeout and was reported as
// "tidak menjawab". A timeout while connecting means the server cannot be reached.
TEST_CASE("HTTP transport errors: connecting vs. waiting for an answer", "[ollama]") {
    const std::string url = "http://127.0.0.1:9/api/chat";
    auto connect =
        transport_error(true, url, "Failed to connect to 127.0.0.1 port 9 after 10002 ms: Timeout was reached");
    CHECK(connect.code == ErrorCode::Network);
    CHECK(connect.message == "Tidak bisa terhubung ke " + url + ".");
    CHECK(transport_error(true, url, "Connection timed out after 10001 milliseconds").code == ErrorCode::Network);
    CHECK(transport_error(false, url, "Couldn't connect to server").code == ErrorCode::Network);

    auto slow = transport_error(true, url, "Operation timed out after 300000 milliseconds with 0 bytes received");
    CHECK(slow.code == ErrorCode::Timeout);
    CHECK(slow.message == "Tidak ada jawaban dari " + url + ".");
    CHECK(slow.detail.find("300000") != std::string::npos);
    CHECK(connect_timeout(std::chrono::minutes(5)) == std::chrono::seconds(10));
    CHECK(connect_timeout(std::chrono::seconds(3)) == std::chrono::seconds(3));
}
