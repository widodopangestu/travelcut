#include <cmath>
#include <numbers>
#include <random>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/Speech.hpp"

using namespace tc;
using Catch::Approx;

namespace {

constexpr int kRate = kSpeechSampleRate;

// Appends `seconds` of a tone (amplitude 0 = silence) plus optional background noise.
void add(std::vector<float>& audio, double seconds, double amplitude, double noise = 0.0) {
    static std::mt19937 rng(42);
    std::normal_distribution<float> gauss(0.0F, 1.0F);
    const auto n = static_cast<std::size_t>(seconds * kRate);
    const std::size_t start = audio.size();
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(start + i) / kRate;
        audio.push_back(static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * 220.0 * t) +
                                           noise * static_cast<double>(gauss(rng))));
    }
}

double seconds(std::size_t samples) {
    return static_cast<double>(samples) / kRate;
}

}  // namespace

TEST_CASE("VAD finds speech between silences", "[vad]") {
    std::vector<float> audio;
    add(audio, 2.0, 0.0);
    add(audio, 1.5, 0.3);  // "speech"
    add(audio, 3.0, 0.0);
    add(audio, 1.0, 0.2);
    add(audio, 2.0, 0.0);
    const auto regions = detect_speech(audio);
    REQUIRE(regions.size() == 2);
    CHECK(seconds(regions[0].begin) == Approx(1.7).margin(0.05));  // padded by 0.3 s
    CHECK(seconds(regions[0].end) == Approx(3.8).margin(0.05));
    CHECK(seconds(regions[1].begin) == Approx(6.2).margin(0.05));
    CHECK(seconds(regions[1].end) == Approx(7.8).margin(0.05));
}

TEST_CASE("VAD merges short pauses and drops short bursts", "[vad]") {
    std::vector<float> audio;
    add(audio, 1.0, 0.0);
    add(audio, 1.0, 0.3);
    add(audio, 0.5, 0.0);  // pause shorter than merge_gap
    add(audio, 1.0, 0.3);
    add(audio, 2.0, 0.0);
    add(audio, 0.1, 0.5);  // a clap
    add(audio, 2.0, 0.0);
    const auto regions = detect_speech(audio);
    REQUIRE(regions.size() == 1);
    CHECK(seconds(regions[0].end - regions[0].begin) == Approx(3.1).margin(0.1));
}

TEST_CASE("VAD on silence, empty input and constant loud audio", "[vad]") {
    std::vector<float> silent;
    add(silent, 3.0, 0.0);
    CHECK(detect_speech(silent).empty());
    CHECK(detect_speech({}).empty());

    std::vector<float> loud;
    add(loud, 5.0, 0.3);  // a clip that is speech from start to end must not be skipped
    const auto regions = detect_speech(loud);
    REQUIRE(regions.size() == 1);
    CHECK(regions[0].begin == 0);
    CHECK(regions[0].end == loud.size());
}

TEST_CASE("VAD ignores steady background noise", "[vad]") {
    std::vector<float> audio;
    add(audio, 3.0, 0.0, 0.003);  // quiet room noise (about -50 dBFS)
    add(audio, 1.0, 0.3, 0.003);
    add(audio, 3.0, 0.0, 0.003);
    const auto regions = detect_speech(audio);
    REQUIRE(regions.size() == 1);
    CHECK(seconds(regions[0].begin) == Approx(2.7).margin(0.1));
}

TEST_CASE("whisper tokens become words", "[speech]") {
    const std::vector<TokenPiece> tokens = {
        {"[_BEG_]", 0.0, 0.0, 1.0}, {" Se", 0.10, 0.20, 0.9}, {"lamat", 0.20, 0.40, 0.7}, {" pagi", 0.50, 0.90, 0.8},
        {",", 0.90, 0.95, 0.99},    {" Pa", 1.0, 1.1, 0.6},   {"rang", 1.1, 1.2, 0.6},    {"tritis", 1.2, 1.5, 0.6},
        {"!", 1.5, 1.55, 0.99},     {" ", 1.6, 1.6, 0.5},     {"<|endoftext|>", 2, 2, 1}};
    const auto words = tokens_to_words(tokens);
    REQUIRE(words.size() == 3);
    CHECK(words[0].text == "Selamat");
    CHECK(words[0].start_s == Approx(0.10));
    CHECK(words[0].end_s == Approx(0.40));
    CHECK(words[0].probability == Approx(0.8));
    CHECK(words[1].text == "pagi,");
    CHECK(words[1].probability == Approx(0.8));  // punctuation does not change it
    CHECK(words[2].text == "Parangtritis!");
    CHECK(words[2].end_s == Approx(1.55));
    CHECK(tokens_to_words({}).empty());
    // A first token without a leading space still starts a word.
    CHECK(tokens_to_words({{"Halo", 0, 1, 1}}).front().text == "Halo");
}
