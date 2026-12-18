#include <cmath>
#include <numbers>
#include <random>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/FootageQuality.hpp"

using namespace tc;
using models::IssueSeverity;
using models::IssueType;

namespace {

std::vector<FrameStats> steady(int count, double fps = 6.0) {
    std::vector<FrameStats> frames;
    for (int i = 0; i < count; ++i) {
        FrameStats f;
        f.time_s = i / fps;
        f.sharpness = 200.0;
        f.mean_luma = 120.0;
        f.dark_fraction = 0.01;
        f.bright_fraction = 0.01;
        f.motion_confidence = 0.6;
        frames.push_back(f);
    }
    return frames;
}

bool has(const std::vector<models::QualityIssue>& issues, IssueType type) {
    return std::ranges::any_of(issues, [&](const auto& i) { return i.type == type; });
}

const models::QualityIssue& get(const std::vector<models::QualityIssue>& issues, IssueType type) {
    return *std::ranges::find_if(issues, [&](const auto& i) { return i.type == type; });
}

const SceneRange kAll{0.0, 10.0};

}  // namespace

TEST_CASE("steady, sharp, well-exposed frames have no issues", "[quality]") {
    CHECK(assess_video(steady(60), kAll, 320).empty());
    CHECK(assess_video({}, kAll, 320).empty());
}

TEST_CASE("hand shake is flagged but a smooth pan is not", "[quality]") {
    auto pan = steady(60);
    for (auto& f : pan) {
        f.dx = 12.0;  // fast, even pan
    }
    CHECK_FALSE(has(assess_video(pan, kAll, 320), IssueType::Shaky));

    auto shaky = steady(60);
    std::mt19937 rng(7);
    std::normal_distribution<double> jitter(0.0, 6.0);
    for (auto& f : shaky) {
        f.dx = jitter(rng);
        f.dy = jitter(rng);
    }
    const auto issues = assess_video(shaky, kAll, 320);
    REQUIRE(has(issues, IssueType::Shaky));
    CHECK(get(issues, IssueType::Shaky).severity == IssueSeverity::Major);

    // Unknown motion (low confidence) is not counted as shake.
    for (auto& f : shaky) {
        f.motion_confidence = 0.01;
    }
    CHECK_FALSE(has(assess_video(shaky, kAll, 320), IssueType::Shaky));
}

TEST_CASE("blur and exposure problems are graded", "[quality]") {
    auto frames = steady(60);
    for (auto& f : frames) {
        f.sharpness = 20.0;
    }
    auto issues = assess_video(frames, kAll, 320);
    REQUIRE(has(issues, IssueType::Blurry));
    CHECK(get(issues, IssueType::Blurry).severity == IssueSeverity::Minor);
    for (auto& f : frames) {
        f.sharpness = 4.0;
        f.mean_luma = 15.0;
        f.dark_fraction = 0.8;
    }
    issues = assess_video(frames, kAll, 320);
    CHECK_FALSE(has(issues, IssueType::Blurry));  // too dark to judge sharpness
    CHECK(get(issues, IssueType::TooDark).severity == IssueSeverity::Major);
    for (auto& f : frames) {
        f.mean_luma = 120.0;
        f.dark_fraction = 0.0;
    }
    CHECK(get(assess_video(frames, kAll, 320), IssueType::Blurry).severity == IssueSeverity::Major);
    for (auto& f : frames) {
        f.sharpness = 200.0;
        f.mean_luma = 230.0;
        f.dark_fraction = 0.0;
        f.bright_fraction = 0.4;
    }
    issues = assess_video(frames, kAll, 320);
    CHECK(get(issues, IssueType::TooBright).severity == IssueSeverity::Minor);
    CHECK_FALSE(has(issues, IssueType::TooDark));
}

TEST_CASE("only frames inside the scene count", "[quality]") {
    auto frames = steady(60);
    for (std::size_t i = 30; i < frames.size(); ++i) {
        frames[i].sharpness = 2.0;
    }
    CHECK(assess_video(frames, SceneRange{0.0, 5.0}, 320).empty());
    CHECK(has(assess_video(frames, SceneRange{5.0, 10.0}, 320), IssueType::Blurry));
}

namespace {

constexpr int kRate = 16000;

std::vector<float> sine(double seconds, double hz, double amplitude) {
    std::vector<float> s;
    for (int i = 0; i < static_cast<int>(seconds * kRate); ++i) {
        s.push_back(static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * hz * i / kRate)));
    }
    return s;
}

std::vector<float> white_noise(double seconds, double amplitude) {
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(-1.0F, 1.0F);
    std::vector<float> s;
    for (int i = 0; i < static_cast<int>(seconds * kRate); ++i) {
        s.push_back(static_cast<float>(amplitude) * u(rng));
    }
    return s;
}

// Wind: strong rumble well below 200 Hz.
std::vector<float> rumble(double seconds) {
    std::vector<float> s = white_noise(seconds, 0.6);
    double y = 0.0;
    for (auto& x : s) {
        y += 0.01 * (x - y);  // one-pole low-pass ~25 Hz
        x = static_cast<float>(y * 6.0);
    }
    return s;
}

}  // namespace

TEST_CASE("audio windows measure level, rumble, flatness and clipping", "[quality][audio]") {
    const auto tone = analyze_audio(sine(2.0, 1000.0, 0.3));
    REQUIRE(tone.size() == 4);
    CHECK(tone[1].start_s == 0.5);
    CHECK(tone[0].rms_db == Catch::Approx(20 * std::log10(0.3 / std::sqrt(2.0))).margin(0.2));
    CHECK(tone[0].low_ratio < 0.05);
    CHECK(tone[0].flatness < 0.1);
    CHECK(tone[0].clipped_runs == 0);

    CHECK(analyze_audio(white_noise(1.0, 0.5))[0].flatness > 0.35);
    CHECK(analyze_audio(rumble(1.0))[1].low_ratio > 0.65);
    auto clipped = sine(1.0, 100.0, 3.0);
    for (auto& x : clipped) {
        x = std::clamp(x, -1.0F, 1.0F);
    }
    CHECK(analyze_audio(clipped)[0].clipped_runs > 0);
    const std::vector<float> silence(kRate, 0.0F);
    CHECK(analyze_audio(silence)[0].rms_db == -120.0);
    CHECK(analyze_audio({}).empty());
}

TEST_CASE("wind, loud surf and clipped audio are flagged per scene", "[quality][audio]") {
    const SceneRange scene{0.0, 4.0};
    CHECK(assess_audio(analyze_audio(sine(4.0, 300.0, 0.2)), scene).empty());

    const auto wind = assess_audio(analyze_audio(rumble(4.0)), scene);
    REQUIRE(has(wind, IssueType::Wind));
    CHECK(get(wind, IssueType::Wind).severity == IssueSeverity::Major);
    CHECK_FALSE(has(wind, IssueType::Noise));

    const auto surf = assess_audio(analyze_audio(white_noise(4.0, 0.5)), scene);
    CHECK(has(surf, IssueType::Noise));
    CHECK_FALSE(has(surf, IssueType::Wind));

    auto loud = sine(4.0, 200.0, 2.0);
    for (auto& x : loud) {
        x = std::clamp(x, -1.0F, 1.0F);
    }
    const auto clipped = assess_audio(analyze_audio(loud), scene);
    REQUIRE(has(clipped, IssueType::AudioClipping));
    CHECK(get(clipped, IssueType::AudioClipping).severity == IssueSeverity::Major);

    // Windows outside the scene are ignored; no windows at all means no verdict.
    CHECK(assess_audio(analyze_audio(rumble(4.0)), SceneRange{10.0, 12.0}).empty());
}

TEST_CASE("clip checks: too short and vertical", "[quality]") {
    models::Clip clip;
    clip.duration_s = 2.0;
    clip.width = 1920;
    clip.height = 1080;
    auto issues = assess_clip(clip);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].type == IssueType::TooShort);
    CHECK(issues[0].detail.find("2.0 detik") != std::string::npos);

    clip.duration_s = 10.0;
    CHECK(assess_clip(clip).empty());
    clip.width = 1080;  // displayed size, rotation already applied
    clip.height = 1920;
    clip.rotation = 90;
    issues = assess_clip(clip);
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].type == IssueType::Vertical);
}
