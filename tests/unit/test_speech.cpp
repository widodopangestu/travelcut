#include <cmath>
#include <numbers>
#include <random>
#include <tuple>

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

namespace {

models::TranscriptSegment segment_of(double start, double end,
                                     std::vector<std::tuple<std::string, double, double>> words) {
    models::TranscriptSegment s;
    s.start_s = start;
    s.end_s = end;
    for (auto& [text, a, b] : words) {
        if (!s.text.empty()) {
            s.text += ' ';
        }
        s.text += text;
        s.words.push_back(models::Word{a, b, text, 0.9});
    }
    return s;
}

}  // namespace

// Regression: a clip with only a steady tone (no speech) was transcribed as
// "Terima kasih telah menonton!" with impossible word timings (Fase 7A trial with real models).
TEST_CASE("known whisper hallucinations with impossible timing are dropped", "[speech]") {
    const auto hallucinated = segment_of(
        0.0, 7.98, {{"Terima", 0.0, 4.34}, {"kasih", 4.34, 7.98}, {"telah", 7.98, 7.98}, {"menonton!", 7.98, 7.98}});
    CHECK(looks_hallucinated(hallucinated));

    // The same words spoken normally (an outro to the camera) are kept.
    const auto spoken =
        segment_of(2.0, 4.0, {{"Terima", 2.0, 2.4}, {"kasih", 2.4, 2.8}, {"sudah", 2.8, 3.2}, {"menonton!", 3.2, 3.9}});
    CHECK_FALSE(looks_hallucinated(spoken));

    // Impossible timing alone is not enough: real words are never dropped for timing only.
    const auto odd_timing = segment_of(0.0, 8.0, {{"Ombaknya", 0.0, 6.0}, {"besar", 6.0, 8.0}});
    CHECK_FALSE(looks_hallucinated(odd_timing));

    // Case, punctuation, English and repeated phrases.
    CHECK(looks_hallucinated(segment_of(0.0, 6.0, {{"Thanks", 0.0, 5.9}, {"for", 5.9, 5.9}, {"watching.", 5.9, 6.0}})));
    CHECK(looks_hallucinated(segment_of(
        0.0, 9.0, {{"Terima", 0.0, 4.0}, {"kasih.", 4.0, 4.0}, {"Terima", 4.0, 8.9}, {"kasih.", 8.9, 9.0}})));
    CHECK(looks_hallucinated(segment_of(
        0.0, 10.0,
        {{"Jangan", 0.0, 0.0}, {"lupa", 0.0, 0.0}, {"like", 0.0, 9.0}, {"dan", 9.0, 9.0}, {"subscribe", 9.0, 10.0}})));
    // A slow segment (under one word per second over several seconds) counts as impossible timing.
    CHECK(looks_hallucinated(segment_of(0.0, 6.0, {{"Terima", 0.5, 2.0}, {"kasih", 3.0, 5.5}})));

    models::TranscriptSegment empty;
    CHECK_FALSE(looks_hallucinated(empty));
}

// Regression: sentences whisper invented over mall noise ended up in the subtitles and kept the
// planner from cutting the clip, because one "sentence" covered all of it.
TEST_CASE("invented sentences over background noise are dropped", "[speech]") {
    CHECK(looks_hallucinated(segment_of(0.0, 23.0,
                                        {{"Jangan", 0.1, 9.5},
                                         {"lupa", 9.5, 12.0},
                                         {"like,", 12.0, 14.1},
                                         {"share,", 14.2, 17.0},
                                         {"dan", 17.0, 18.7},
                                         {"subscribe", 18.7, 21.0},
                                         {"channel", 21.0, 22.5},
                                         {"ini", 22.5, 22.9}})));
    CHECK(looks_hallucinated(segment_of(0.0, 30.0, {{"selamat", 0.1, 13.1}, {"menikmati", 13.1, 30.0}})));
    CHECK_FALSE(looks_hallucinated(segment_of(0.0, 1.2, {{"Selamat", 0.1, 0.5}, {"menikmati!", 0.5, 1.1}})));

    // A description of a sound is not speech, whatever its timing.
    CHECK(looks_hallucinated(segment_of(0.0, 23.6, {{"*mengisah*", 0.1, 23.6}})));
    CHECK(looks_hallucinated(segment_of(0.0, 1.0, {{"[Musik]", 0.0, 1.0}})));
    CHECK(looks_hallucinated(segment_of(0.0, 1.0, {{"(tepuk", 0.0, 0.5}, {"tangan)", 0.5, 1.0}})));
    CHECK_FALSE(
        looks_hallucinated(segment_of(0.0, 1.0, {{"(eh)", 0.0, 0.3}, {"ayo", 0.3, 0.6}, {"(sini)", 0.6, 1.0}})));
    CHECK_FALSE(looks_hallucinated(segment_of(0.0, 1.0, {{"*wah*", 0.0, 0.5}, {"bagus", 0.5, 1.0}})));
}

TEST_CASE("drop_hallucinations keeps the real speech around them", "[speech]") {
    std::vector<models::TranscriptSegment> segments = {
        segment_of(0.0, 1.5, {{"Ayo", 0.0, 0.5}, {"ke", 0.5, 0.7}, {"pantai", 0.7, 1.4}}),
        segment_of(
            10.0, 17.98,
            {{"Terima", 10.0, 14.3}, {"kasih", 14.3, 17.98}, {"telah", 17.98, 17.98}, {"menonton!", 17.98, 17.98}}),
        segment_of(20.0, 21.0, {{"Wah", 20.0, 20.4}, {"indah", 20.4, 21.0}}),
    };
    CHECK(drop_hallucinations(segments) == 1);
    REQUIRE(segments.size() == 2);
    CHECK(segments[0].text == "Ayo ke pantai");
    CHECK(segments[1].text == "Wah indah");
}
