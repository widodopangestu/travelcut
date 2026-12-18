#include <cmath>
#include <cstring>
#include <numbers>
#include <random>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "core/Document.hpp"
#include "services/FFmpeg.hpp"
#include "stages/AnalyzeStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

cv::Mat texture(int seed, int width, int height) {
    cv::Mat m(height, width, CV_8UC1);
    std::mt19937 rng(static_cast<unsigned>(seed));
    std::uniform_int_distribution<int> v(0, 255);
    for (int y = 0; y < height; y += 8) {
        for (int x = 0; x < width; x += 8) {
            m(cv::Rect(x, y, std::min(8, width - x), std::min(8, height - y))).setTo(v(rng));
        }
    }
    return m;
}

struct LlmCalls {
    int factory_calls{0};
    std::vector<LlmRequest> requests;
    bool fail_factory{false};
};

class FakeVision final : public ILlmProvider {
public:
    explicit FakeVision(LlmCalls& calls) : calls_(calls) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu-vl"; }
    [[nodiscard]] bool supports_images() const override { return true; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        calls_.requests.push_back(request);
        return LlmResponse{{{"description", "Pemandangan pantai dengan ombak."},
                            {"category", "establishing"},
                            {"scores", {{"beauty", 8}, {"family", 2}, {"moment", 5}}}},
                           {"ollama", "palsu-vl", request.prompt, request.prompt_version}};
    }

private:
    LlmCalls& calls_;
};

// A 6 s landscape clip whose picture changes at 3 s; keyframes are sharp unless `blurry_keyframes`.
struct AnalyzeFixture : test::StageFixture {
    test::FakeProcessRunner process;
    LlmCalls llm;
    bool blurry_keyframes{false};

    AnalyzeFixture() {
        models::Clip clip;
        clip.id = "pantai-1";
        clip.source_path = (footage / "pantai.mp4").string();
        clip.duration_s = 6.0;
        clip.width = 640;
        clip.height = 360;
        clip.has_audio = true;
        clip.proxy_path = "proxy/pantai-1.mp4";
        REQUIRE(save_document(project_dir() / "clips.json", models::ClipList{1, {clip}, {}}).has_value());

        models::Transcript transcript;
        transcript.language = "id";
        models::TranscriptSegment seg;
        seg.words = {{0.5, 0.9, "wah", 0.9}, {1.0, 1.4, "\"ombaknya\"", 0.9}, {4.0, 4.5, "pulang", 0.9}};
        transcript.clips.push_back(models::ClipTranscript{"pantai-1", {seg}});
        REQUIRE(save_document(project_dir() / "transcript.json", transcript).has_value());

        process.handler = [this](const std::vector<std::string>& argv) -> std::optional<Result<ProcessResult>> {
            const auto has = [&](std::string_view a) { return std::ranges::find(argv, a) != argv.end(); };
            if (has("rawvideo")) {
                std::string out;
                for (int i = 0; i < 36; ++i) {
                    const auto f = texture(i < 18 ? 1 : 2, 320, 180);
                    out.append(reinterpret_cast<const char*>(f.data), f.total());  // NOLINT
                }
                return ProcessResult{0, out, ""};
            }
            if (has("f32le")) {
                std::vector<float> s;
                for (int i = 0; i < 6 * 16000; ++i) {
                    s.push_back(static_cast<float>(0.1 * std::sin(2.0 * std::numbers::pi * 300.0 * i / 16000.0)));
                }
                std::string out(s.size() * sizeof(float), '\0');
                std::memcpy(out.data(), s.data(), out.size());
                return ProcessResult{0, out, ""};
            }
            if (has("-frames:v")) {
                cv::Mat image = blurry_keyframes ? cv::Mat(540, 960, CV_8UC3, cv::Scalar(90, 120, 150))
                                                 : cv::Mat(540, 960, CV_8UC3);
                if (!blurry_keyframes) {
                    cv::randu(image, cv::Scalar::all(0), cv::Scalar::all(255));
                }
                cv::imwrite(argv.back(), image);
                return ProcessResult{0, "", ""};
            }
            return std::nullopt;
        };
    }

    AnalyzeStage stage() {
        return AnalyzeStage(process, [this](std::string_view task) -> Result<std::unique_ptr<ILlmProvider>> {
            ++llm.factory_calls;
            CHECK(task == "vision_keyframe");
            if (llm.fail_factory) {
                return make_error(ErrorCode::Network, "Ollama tidak bisa dihubungi.");
            }
            return std::unique_ptr<ILlmProvider>(std::make_unique<FakeVision>(llm));
        });
    }

    models::SceneList scenes() {
        auto s = load_document<models::SceneList>(project_dir() / "scenes.json");
        REQUIRE(s.has_value());
        return *s;
    }
};

}  // namespace

TEST_CASE("analyze splits scenes, saves keyframes and describes them", "[analyze]") {
    AnalyzeFixture f;
    auto stage = f.stage();
    auto ctx = f.ctx();
    CHECK_FALSE(stage.is_complete(ctx));
    auto result = stage.run(ctx);
    INFO((result ? std::string() : result.error().message));
    REQUIRE(result.has_value());

    const auto list = f.scenes();
    REQUIRE(list.scenes.size() == 2);
    const auto& first = list.scenes[0];
    CHECK(first.id == "pantai-1-s01");
    CHECK(first.start_s == 0.0);
    CHECK(std::abs(first.end_s - 3.0) < 0.2);
    CHECK(list.scenes[1].end_s == 6.0);
    REQUIRE(first.keyframes.size() == 1);
    CHECK(first.keyframes[0].path == "keyframes/pantai-1-s01-1.jpg");
    CHECK_FALSE(first.keyframes[0].blurry);
    CHECK(fs::exists(f.project_dir() / first.keyframes[0].path));
    CHECK(cv::imread((f.project_dir() / first.keyframes[0].path).string()).cols == 768);
    CHECK(first.description == "Pemandangan pantai dengan ombak.");
    CHECK(first.category == models::ShotCategory::Establishing);
    REQUIRE(first.scores.has_value());
    CHECK(first.scores->beauty == 8.0);
    REQUIRE(list.generated_by.has_value());
    CHECK(list.generated_by->prompt == "describe_keyframe");
    CHECK(list.generated_by->model == "palsu-vl");

    REQUIRE(f.llm.requests.size() == 2);
    CHECK(f.llm.factory_calls == 1);
    const auto& request = f.llm.requests[0];
    CHECK(request.images_base64.size() == 1);
    CHECK_THAT(request.user, ContainsSubstring("wah 'ombaknya'"));
    CHECK_THAT(request.user, !ContainsSubstring("pulang"));
    CHECK_THAT(request.user, ContainsSubstring("mendatar"));
    CHECK_THAT(f.llm.requests[1].user, ContainsSubstring("pulang"));

    CHECK_FALSE(fs::exists(f.project_dir() / "tmp" / "pantai-1-s01-1.bmp"));
    CHECK(f.progress.back().percent == 100.0);
    CHECK(stage.is_complete(ctx));

    // Resume: nothing left to do.
    const auto calls = f.process.calls.size();
    REQUIRE(stage.run(ctx).has_value());
    CHECK(f.process.calls.size() == calls);
    CHECK(f.llm.requests.size() == 2);
}

TEST_CASE("analyze keeps quality results when Ollama is unreachable", "[analyze]") {
    AnalyzeFixture f;
    f.llm.fail_factory = true;
    auto stage = f.stage();
    auto ctx = f.ctx();
    auto result = stage.run(ctx);
    REQUIRE_FALSE(result.has_value());
    CHECK_THAT(result.error().message, ContainsSubstring("Ollama tidak bisa dihubungi."));
    CHECK_THAT(result.error().message, ContainsSubstring("lanjutkan dengan: travelcut run trip"));
    CHECK_THAT(result.error().message, !ContainsSubstring("--from"));  // --from would start over
    const auto saved = f.scenes();
    REQUIRE(saved.scenes.size() == 2);
    CHECK(saved.scenes[0].description.empty());
    CHECK_FALSE(stage.is_complete(ctx));

    // Next run only describes; the video is not analysed again.
    f.llm.fail_factory = false;
    const auto calls = f.process.calls.size();
    REQUIRE(stage.run(ctx).has_value());
    CHECK(f.process.calls.size() == calls);
    CHECK(f.llm.requests.size() == 2);
    CHECK(stage.is_complete(ctx));
}

TEST_CASE("a fresh analyze run starts over", "[analyze]") {
    AnalyzeFixture f;
    auto stage = f.stage();
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    REQUIRE(f.llm.requests.size() == 2);
    test::write_file(f.project_dir() / "keyframes" / "usang-s01-1.jpg", "lama");
    ctx.fresh = true;
    REQUIRE(stage.run(ctx).has_value());
    CHECK(f.llm.requests.size() == 4);
    CHECK(f.scenes().scenes.size() == 2);
    CHECK_FALSE(fs::exists(f.project_dir() / "keyframes" / "usang-s01-1.jpg"));
}

TEST_CASE("blurry keyframes are never sent to the LLM", "[analyze]") {
    AnalyzeFixture f;
    f.blurry_keyframes = true;
    auto stage = f.stage();
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    const auto list = f.scenes();
    REQUIRE_FALSE(list.scenes.empty());
    CHECK(list.scenes[0].keyframes[0].blurry);
    CHECK_FALSE(needs_description(list.scenes[0]));
    CHECK(f.llm.factory_calls == 0);
    CHECK(stage.is_complete(ctx));
}

TEST_CASE("analyze explains missing inputs", "[analyze]") {
    test::StageFixture f;
    test::FakeProcessRunner process;
    AnalyzeStage stage(process, [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
        return make_error(ErrorCode::Internal, "tidak dipakai");
    });
    auto ctx = f.ctx();
    auto no_clips = stage.run(ctx);
    REQUIRE_FALSE(no_clips.has_value());
    CHECK_THAT(no_clips.error().message, ContainsSubstring("--to ingest"));

    models::Clip clip;
    clip.id = "a";
    clip.source_path = "/footage/a.mp4";
    clip.duration_s = 5.0;
    REQUIRE(save_document(f.project_dir() / "clips.json", models::ClipList{1, {clip}, {}}).has_value());
    auto no_proxy = stage.run(ctx);
    REQUIRE_FALSE(no_proxy.has_value());
    CHECK_THAT(no_proxy.error().message, ContainsSubstring("--from ingest"));
    CHECK(stage.name() == "analyze");
}

TEST_CASE("scenes of removed clips are dropped", "[analyze]") {
    AnalyzeFixture f;
    models::Scene old;
    old.id = "hilang-s01";
    old.clip_id = "hilang";
    old.end_s = 2.0;
    REQUIRE(save_document(f.project_dir() / "scenes.json", models::SceneList{1, {old}, std::nullopt}).has_value());
    auto stage = f.stage();
    auto ctx = f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    for (const auto& s : f.scenes().scenes) {
        CHECK(s.clip_id == "pantai-1");
    }
}

TEST_CASE("speech_in_range picks the words of a scene", "[analyze]") {
    models::Transcript t;
    models::TranscriptSegment seg;
    for (int i = 0; i < 200; ++i) {
        seg.words.push_back({i * 0.1, i * 0.1 + 0.05, "kata", 0.9});
    }
    t.clips.push_back(models::ClipTranscript{"a", {seg}});
    CHECK(speech_in_range(&t, "a", 0.0, 0.25) == "kata kata kata");
    CHECK(speech_in_range(&t, "b", 0.0, 10.0).empty());
    CHECK(speech_in_range(nullptr, "a", 0.0, 10.0).empty());
    CHECK(speech_in_range(&t, "a", 0.0, 100.0).size() <= kMaxSpeechChars);
    CHECK(scene_id("klip", 0) == "klip-s01");
    CHECK(scene_id("klip", 11) == "klip-s12");
}

TEST_CASE("analysis ffmpeg arguments match golden files", "[analyze][golden]") {
    const ToolsConfig tools;
    CHECK(test::golden_mismatch("analysis_frames",
                                analysis_frames_args(tools, "/work/proxy/a.mp4", 320, 180, kAnalysisFps))
              .empty());
    CHECK(test::golden_mismatch("analysis_audio", analysis_audio_args(tools, "/footage/A.MOV")).empty());
    CHECK(
        test::golden_mismatch("keyframe", keyframe_args(tools, "/work/proxy/a.mp4", 12.5, "/work/tmp/k.bmp")).empty());
}
