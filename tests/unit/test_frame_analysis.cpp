#include <random>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "core/FrameAnalysis.hpp"
#include "core/SceneDetector.hpp"

using namespace tc;
using Catch::Approx;

namespace {

constexpr int kW = 320;
constexpr int kH = 180;

// Textured test picture; `seed` changes the content, (ox, oy) shifts it like a camera move.
cv::Mat picture(int seed, int ox = 0, int oy = 0) {
    cv::Mat big(kH + 80, kW + 80, CV_8UC1);
    std::mt19937 rng(static_cast<unsigned>(seed));
    std::uniform_int_distribution<int> value(0, 255);
    for (int y = 0; y < big.rows; y += 10) {
        for (int x = 0; x < big.cols; x += 10) {
            big(cv::Rect(x, y, std::min(10, big.cols - x), std::min(10, big.rows - y))).setTo(value(rng));
        }
    }
    return big(cv::Rect(40 + ox, 40 + oy, kW, kH)).clone();
}

std::span<const std::uint8_t> bytes(const cv::Mat& m) {
    return {m.ptr<std::uint8_t>(), m.total()};
}

}  // namespace

TEST_CASE("analysis frame size keeps the aspect ratio with even sides", "[analysis]") {
    CHECK(analysis_frame_size(1920, 1080).width == 320);
    CHECK(analysis_frame_size(1920, 1080).height == 180);
    CHECK(analysis_frame_size(1080, 1920).width == 180);
    CHECK(analysis_frame_size(1080, 1920).height == 320);
    CHECK(analysis_frame_size(1440, 1080).height == 240);
    CHECK(analysis_frame_size(0, 0).width == 320);
}

TEST_CASE("sharpness drops when the picture is blurred", "[analysis]") {
    const cv::Mat sharp = picture(1);
    cv::Mat soft;
    cv::GaussianBlur(sharp, soft, cv::Size(0, 0), 3.0);
    const double a = laplacian_variance(bytes(sharp), kW, kH);
    const double b = laplacian_variance(bytes(soft), kW, kH);
    CHECK(a > 10 * b);
}

TEST_CASE("frame analyzer measures exposure, motion and cuts", "[analysis]") {
    FrameAnalyzer analyzer(kW, kH, 6.0);
    const auto first = analyzer.add(bytes(picture(1)));
    CHECK(first.time_s == 0.0);
    CHECK(first.cut_score == 0.0);
    const auto moved = analyzer.add(bytes(picture(1, 6, -4)));
    CHECK(moved.time_s == Approx(1.0 / 6.0));
    CHECK(moved.motion_confidence > 0.1);
    CHECK(std::abs(moved.dx) == Approx(6.0).margin(0.6));
    CHECK(std::abs(moved.dy) == Approx(4.0).margin(0.6));
    CHECK(moved.cut_score < 0.35);
    const auto cut = analyzer.add(bytes(picture(99)));
    CHECK(cut.cut_score > 0.35);

    const auto dark = analyzer.add(bytes(cv::Mat(kH, kW, CV_8UC1, cv::Scalar(5))));
    CHECK(dark.mean_luma == Approx(5.0));
    CHECK(dark.dark_fraction == Approx(1.0));
    const auto bright = analyzer.add(bytes(cv::Mat(kH, kW, CV_8UC1, cv::Scalar(253))));
    CHECK(bright.bright_fraction == Approx(1.0));
    CHECK(analyzer.frames().size() == 5);
}

TEST_CASE("frame analyzer assembles frames from arbitrary stream chunks", "[analysis]") {
    FrameAnalyzer analyzer(kW, kH, 6.0);
    std::string stream;
    for (int i = 0; i < 3; ++i) {
        const auto f = picture(i);
        stream.append(reinterpret_cast<const char*>(f.data), f.total());  // NOLINT
    }
    stream.append(100, '\0');  // incomplete fourth frame
    for (std::size_t i = 0; i < stream.size(); i += 777) {
        analyzer.feed(std::span<const char>(stream.data() + i, std::min<std::size_t>(777, stream.size() - i)));
    }
    CHECK(analyzer.frames().size() == 3);
    CHECK(analyzer.frame_bytes() == static_cast<std::size_t>(kW * kH));
}

namespace {

std::vector<FrameStats> stats_with_cuts(int count, std::vector<int> cut_frames, double fps = 6.0) {
    std::vector<FrameStats> frames;
    for (int i = 0; i < count; ++i) {
        FrameStats f;
        f.time_s = i / fps;
        f.cut_score = std::ranges::find(cut_frames, i) != cut_frames.end() ? 0.8 : 0.03;
        frames.push_back(f);
    }
    return frames;
}

}  // namespace

TEST_CASE("scene detector splits at cuts", "[analysis][scenes]") {
    const auto scenes = detect_scenes(stats_with_cuts(60, {18, 42}), 10.0);
    REQUIRE(scenes.size() == 3);
    CHECK(scenes[0].start_s == 0.0);
    CHECK(scenes[0].end_s == Approx(3.0));
    CHECK(scenes[1].end_s == Approx(7.0));
    CHECK(scenes[2].end_s == 10.0);
}

TEST_CASE("scene detector ignores flashes, too-short scenes and steady high motion", "[analysis][scenes]") {
    // Cut 0.5 s after the start and 0.5 s before the end are too short to stand alone.
    CHECK(detect_scenes(stats_with_cuts(60, {3, 57}), 10.0).size() == 1);
    // Two cuts 0.33 s apart: the second is merged.
    CHECK(detect_scenes(stats_with_cuts(60, {24, 26}), 10.0).size() == 2);
    // A fast pan: every frame differs a lot, none stands out.
    auto pan = stats_with_cuts(60, {});
    for (auto& f : pan) {
        f.cut_score = 0.5;
    }
    CHECK(detect_scenes(pan, 10.0).size() == 1);
}

TEST_CASE("scene detector splits long scenes and handles empty input", "[analysis][scenes]") {
    const auto scenes = detect_scenes({}, 75.0);
    REQUIRE(scenes.size() == 3);
    CHECK(scenes[0].end_s == Approx(25.0));
    CHECK(scenes[2].end_s == 75.0);
    CHECK(detect_scenes({}, 2.0).size() == 1);
}
