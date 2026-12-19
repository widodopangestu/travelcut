#include <cmath>
#include <cstring>
#include <numbers>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Document.hpp"
#include "core/Speech.hpp"
#include "stages/TranscribeStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

namespace fs = std::filesystem;

namespace {

// 1 s silence, 2 s tone ("speech"), 1 s silence at 16 kHz.
std::string speech_like_f32() {
    std::vector<float> samples;
    for (int i = 0; i < 4 * kSpeechSampleRate; ++i) {
        const double t = static_cast<double>(i) / kSpeechSampleRate;
        const bool speaking = t >= 1.0 && t < 3.0;
        samples.push_back(speaking ? static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * 200.0 * t)) : 0.0F);
    }
    std::string bytes(samples.size() * sizeof(float), '\0');
    std::memcpy(bytes.data(), samples.data(), bytes.size());
    return bytes;
}

struct SpeechCalls {
    std::vector<std::size_t> sample_counts;
    std::vector<std::string> prompts;
};

class FakeSpeech final : public ISpeechEngine {
public:
    explicit FakeSpeech(SpeechCalls& calls) : calls_(calls) {}

    [[nodiscard]] std::string model_name() const override { return "palsu.bin"; }
    Result<std::vector<models::TranscriptSegment>> transcribe(std::span<const float> samples,
                                                              const SpeechOptions& options,
                                                              const std::function<void(double)>& on_percent,
                                                              std::stop_token /*stop*/) override {
        calls_.sample_counts.push_back(samples.size());
        calls_.prompts.push_back(options.initial_prompt);
        if (on_percent) {
            on_percent(50.0);
        }
        models::TranscriptSegment s;
        s.start_s = 0.3;
        s.end_s = 1.5;
        s.text = "ayo ke parang tritis";
        s.words = {{0.3, 0.5, "ayo", 0.9}, {0.5, 0.7, "ke", 0.9}, {0.7, 1.1, "parang", 0.8}, {1.1, 1.5, "tritis", 0.8}};
        // A whisper hallucination over the tone: dropped by the stage, so neither the transcript
        // nor the SRT contain it.
        models::TranscriptSegment fake;
        fake.start_s = 1.5;
        fake.end_s = 2.6;
        fake.text = "Terima kasih telah menonton!";
        fake.words = {{1.5, 2.6, "Terima", 0.9},
                      {2.6, 2.6, "kasih", 0.9},
                      {2.6, 2.6, "telah", 0.9},
                      {2.6, 2.6, "menonton!", 0.9}};
        return std::vector<models::TranscriptSegment>{s, fake};
    }

private:
    SpeechCalls& calls_;
};

struct Setup {
    test::StageFixture f;
    test::FakeProcessRunner process;
    SpeechCalls calls;
    int engines_made = 0;
    bool engine_missing = false;

    Setup() {
        process.handler = [](const std::vector<std::string>& argv) -> std::optional<Result<ProcessResult>> {
            if (argv.front() == "ffmpeg") {
                test::write_file(argv.back(), speech_like_f32());
                return ProcessResult{0, "progress=end\n", ""};
            }
            return std::nullopt;
        };
        test::write_file(f.paths.glossary_file(), "places: [Parangtritis]\n");
        models::ClipList clips;
        models::Clip a;
        a.id = "a-00000001";
        a.source_path = (f.footage / "a.mov").string();
        a.duration_s = 4.0;
        a.has_audio = true;
        models::Clip b = a;
        b.id = "b-00000002";
        b.source_path = (f.footage / "b.mp4").string();
        b.has_audio = false;
        clips.clips = {a, b};
        REQUIRE(save_document(f.project_dir() / "clips.json", clips).has_value());
    }

    TranscribeStage stage() {
        return TranscribeStage(process, [this]() -> Result<std::unique_ptr<ISpeechEngine>> {
            ++engines_made;
            if (engine_missing) {
                return make_error(ErrorCode::NotFound, "Model whisper tidak ada");
            }
            return std::unique_ptr<ISpeechEngine>(std::make_unique<FakeSpeech>(calls));
        });
    }
};

}  // namespace

TEST_CASE("transcribe skips silence, fixes names and writes transcript and SRT", "[transcribe]") {
    Setup s;
    auto stage = s.stage();
    auto ctx = s.f.ctx();
    CHECK(stage.name() == "transcribe");
    CHECK_FALSE(stage.is_complete(ctx));
    REQUIRE(stage.run(ctx).has_value());
    CHECK(stage.is_complete(ctx));

    // VAD: only the speech region (2 s + 0.3 s padding on both sides) reaches the engine.
    REQUIRE(s.calls.sample_counts.size() == 1);
    CHECK(static_cast<double>(s.calls.sample_counts[0]) / kSpeechSampleRate == Approx(2.6).margin(0.05));
    CHECK_THAT(s.calls.prompts[0], ContainsSubstring("Parangtritis"));

    auto transcript = load_document<models::Transcript>(s.f.project_dir() / "transcript.json");
    REQUIRE(transcript.has_value());
    CHECK(transcript->model == "palsu.bin");
    CHECK(transcript->language == "id");
    REQUIRE(transcript->clips.size() == 2);
    const auto& first = transcript->clips[0];
    CHECK(first.clip_id == "a-00000001");
    REQUIRE(first.segments.size() == 1);
    CHECK(first.segments[0].text == "ayo ke Parangtritis");
    // Times are shifted to the clip: region starts at 0.7 s.
    CHECK(first.segments[0].start_s == Approx(1.0).margin(0.05));
    CHECK(first.segments[0].words.back().end_s == Approx(2.2).margin(0.05));
    CHECK(transcript->clips[1].segments.empty());  // clip without audio

    const auto srt = test::read_file(s.f.project_dir() / "subtitles" / "a-00000001.srt");
    // VAD works in 30 ms frames, so times are within one frame of 1.0 s and 2.2 s.
    CHECK_THAT(srt, StartsWith("1\n00:00:00,990 --> 00:00:02,190\nayo ke Parangtritis\n"));
    CHECK(test::read_file(s.f.project_dir() / "subtitles" / "b-00000002.srt").empty());
    CHECK(fs::is_empty(s.f.project_dir() / "tmp"));  // temporary audio removed
    REQUIRE(s.process.calls.size() == 1);            // no audio extraction for the silent clip

    // Resuming does nothing and does not even load the model.
    s.engines_made = 0;
    REQUIRE(stage.run(ctx).has_value());
    CHECK(s.engines_made == 0);
}

TEST_CASE("transcribe resumes after the clips that are already done", "[transcribe]") {
    Setup s;
    models::Transcript partial;
    partial.model = "palsu.bin";
    partial.clips = {models::ClipTranscript{"a-00000001", {}}, models::ClipTranscript{"lama-0000000", {}}};
    REQUIRE(save_document(s.f.project_dir() / "transcript.json", partial).has_value());
    auto stage = s.stage();
    auto ctx = s.f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    CHECK(s.engines_made == 0);  // only the clip without audio was left
    auto transcript = load_document<models::Transcript>(s.f.project_dir() / "transcript.json");
    REQUIRE(transcript->clips.size() == 2);  // the removed clip is dropped
    CHECK(transcript->clips[0].clip_id == "a-00000001");
    CHECK(transcript->clips[1].clip_id == "b-00000002");
}

// Regression: `travelcut run <p> --from transcribe` after editing the glossary must transcribe
// every clip again instead of keeping the old transcript.
TEST_CASE("a fresh transcribe run ignores the old transcript", "[transcribe]") {
    Setup s;
    auto stage = s.stage();
    auto ctx = s.f.ctx();
    REQUIRE(stage.run(ctx).has_value());
    REQUIRE(s.calls.sample_counts.size() == 1);
    REQUIRE(stage.run(ctx).has_value());
    CHECK(s.calls.sample_counts.size() == 1);  // resumed: nothing to do
    ctx.fresh = true;
    REQUIRE(stage.run(ctx).has_value());
    CHECK(s.calls.sample_counts.size() == 2);
}

TEST_CASE("transcribe errors are actionable", "[transcribe]") {
    SECTION("missing clips.json") {
        test::StageFixture f;
        test::FakeProcessRunner process;
        TranscribeStage stage(process, [] { return Result<std::unique_ptr<ISpeechEngine>>(nullptr); });
        auto ctx = f.ctx();
        CHECK_FALSE(stage.is_complete(ctx));
        auto r = stage.run(ctx);
        REQUIRE_FALSE(r);
        CHECK_THAT(r.error().message, ContainsSubstring("--to ingest"));
    }
    SECTION("missing model") {
        Setup s;
        s.engine_missing = true;
        auto stage = s.stage();
        auto ctx = s.f.ctx();
        auto r = stage.run(ctx);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::NotFound);
    }
    SECTION("broken glossary") {
        Setup s;
        test::write_file(s.f.paths.glossary_file(), "places: 5\n");
        auto stage = s.stage();
        auto ctx = s.f.ctx();
        auto r = stage.run(ctx);
        REQUIRE_FALSE(r);
        CHECK_THAT(r.error().message, ContainsSubstring("glossary.yaml"));
    }
    SECTION("cancelled") {
        Setup s;
        s.f.stop.request_stop();
        auto stage = s.stage();
        auto ctx = s.f.ctx();
        auto r = stage.run(ctx);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::Cancelled);
    }
    SECTION("ffmpeg failure leaves no temporary audio") {
        Setup s;
        s.process.handler = nullptr;
        s.process.programs["ffmpeg"] = ProcessResult{1, "", "Stream map '0:a:0' matches no streams."};
        auto stage = s.stage();
        auto ctx = s.f.ctx();
        auto r = stage.run(ctx);
        REQUIRE_FALSE(r);
        CHECK(fs::is_empty(s.f.project_dir() / "tmp"));
    }
}

TEST_CASE("raw float audio reader", "[transcribe]") {
    test::TempDir dir;
    test::write_file(dir.path() / "a.f32", speech_like_f32());
    auto samples = read_f32_samples(dir.path() / "a.f32");
    REQUIRE(samples.has_value());
    CHECK(samples->size() == 4U * kSpeechSampleRate);
    CHECK_FALSE(read_f32_samples(dir.path() / "tidak-ada.f32").has_value());
}

TEST_CASE("a missing or broken whisper model gives an actionable error", "[transcribe][whisper]") {
    test::TempDir dir;
    auto missing = make_whisper_engine(dir.path() / "ggml-model.bin");
    REQUIRE_FALSE(missing);
    CHECK(missing.error().code == ErrorCode::NotFound);
    CHECK_THAT(missing.error().message, ContainsSubstring("01-instalasi.md"));

    test::write_file(dir.path() / "ggml-rusak.bin", "bukan model whisper");
    auto broken = make_whisper_engine(dir.path() / "ggml-rusak.bin");
    REQUIRE_FALSE(broken);
    CHECK_THAT(broken.error().message, ContainsSubstring("Unduh ulang"));
}
