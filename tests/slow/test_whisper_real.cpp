// Real whisper.cpp model (label "slow", run by hand). The model path comes from
// TRAVELCUT_WHISPER_MODEL, else <DATA>/models/ggml-large-v3-turbo-q5_0.bin; skipped if absent.
// For a real accuracy check run `travelcut run` on footage with Indonesian speech (samples/).

#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>

#include "core/Paths.hpp"
#include "core/Speech.hpp"
#include "services/SpeechEngine.hpp"

using namespace tc;
namespace fs = std::filesystem;

namespace {

fs::path model_path() {
    if (const char* env = std::getenv("TRAVELCUT_WHISPER_MODEL"); env != nullptr) {
        return env;
    }
    auto root = resolve_data_dir(std::nullopt, current_platform(), system_env());
    return root ? *root / "models" / "ggml-large-v3-turbo-q5_0.bin" : fs::path();
}

}  // namespace

TEST_CASE("whisper.cpp loads the model and handles tone and silence", "[slow][whisper]") {
    const auto model = model_path();
    if (model.empty() || !fs::exists(model)) {
        SKIP("model whisper tidak ada: " + model.string());
    }
    auto engine = make_whisper_engine(model);
    REQUIRE(engine.has_value());
    CHECK((*engine)->model_name() == model.filename().string());

    std::vector<float> audio(static_cast<std::size_t>(3 * kSpeechSampleRate), 0.0F);
    for (std::size_t i = kSpeechSampleRate; i < 2U * kSpeechSampleRate; ++i) {
        audio[i] = static_cast<float>(
            0.2 * std::sin(2.0 * std::numbers::pi * 300.0 * static_cast<double>(i) / kSpeechSampleRate));
    }
    double last_percent = -1.0;
    auto result = (*engine)->transcribe(audio, SpeechOptions{}, [&](double p) { last_percent = p; }, {});
    REQUIRE(result.has_value());
    for (const auto& segment : *result) {
        CHECK(segment.end_s >= segment.start_s);
        CHECK(segment.end_s <= 3.5);
    }

    std::stop_source stop;
    stop.request_stop();
    auto cancelled = (*engine)->transcribe(audio, SpeechOptions{}, nullptr, stop.get_token());
    REQUIRE_FALSE(cancelled);
    CHECK(cancelled.error().code == ErrorCode::Cancelled);
}
