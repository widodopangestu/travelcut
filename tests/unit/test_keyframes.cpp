#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "core/Keyframes.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;

namespace {

std::vector<FrameStats> frames_with_sharpness(int count, double fps = 6.0) {
    std::vector<FrameStats> frames;
    for (int i = 0; i < count; ++i) {
        FrameStats f;
        f.time_s = i / fps;
        f.sharpness = 50.0;
        frames.push_back(f);
    }
    return frames;
}

}  // namespace

TEST_CASE("keyframe count depends on scene length", "[keyframes]") {
    const auto frames = frames_with_sharpness(120);
    CHECK(pick_keyframe_times(frames, {0.0, 3.0}).size() == 1);
    CHECK(pick_keyframe_times(frames, {0.0, 8.0}).size() == 2);
    CHECK(pick_keyframe_times(frames, {0.0, 20.0}).size() == 3);
    const auto one = pick_keyframe_times(frames, {0.0, 3.0});
    CHECK(one[0] == Approx(1.5).margin(0.2));
}

TEST_CASE("keyframes move to the sharpest nearby frame", "[keyframes]") {
    auto frames = frames_with_sharpness(120);
    frames[10].sharpness = 500.0;  // 1.67 s, within 0.5 s of the 1.5 s target
    frames[30].sharpness = 900.0;  // 5 s, too far away
    const auto times = pick_keyframe_times(frames, {0.0, 3.0});
    REQUIRE(times.size() == 1);
    CHECK(times[0] == Approx(10.0 / 6.0));
    // Without analysed frames the evenly spread positions are used.
    const auto plain = pick_keyframe_times({}, {2.0, 10.0});
    REQUIRE(plain.size() == 2);
    CHECK(plain[0] == Approx(2.0 + 8.0 / 3.0));
}

TEST_CASE("prepare_keyframe shrinks to 768 px JPEG and measures sharpness", "[keyframes]") {
    test::TempDir dir;
    cv::Mat image(540, 960, CV_8UC3);
    cv::randu(image, cv::Scalar::all(0), cv::Scalar::all(255));
    REQUIRE(cv::imwrite((dir.path() / "in.bmp").string(), image));
    auto sharp = prepare_keyframe(dir.path() / "in.bmp", dir.path() / "out.jpg");
    REQUIRE(sharp.has_value());
    CHECK(sharp->width == 768);
    CHECK(sharp->height == 432);
    const cv::Mat written = cv::imread((dir.path() / "out.jpg").string());
    CHECK(written.cols == 768);
    CHECK(test::read_file(dir.path() / "out.jpg").substr(0, 2) == "\xFF\xD8");

    cv::Mat blurred;
    cv::GaussianBlur(image, blurred, cv::Size(0, 0), 6.0);
    REQUIRE(cv::imwrite((dir.path() / "blur.bmp").string(), blurred));
    auto soft = prepare_keyframe(dir.path() / "blur.bmp", dir.path() / "blur.jpg");
    REQUIRE(soft.has_value());
    CHECK(soft->sharpness < sharp->sharpness / 10);

    // Small images are not enlarged.
    REQUIRE(cv::imwrite((dir.path() / "small.bmp").string(), cv::Mat(180, 320, CV_8UC3, cv::Scalar(9, 9, 9))));
    auto small = prepare_keyframe(dir.path() / "small.bmp", dir.path() / "small.jpg");
    REQUIRE(small.has_value());
    CHECK(small->width == 320);

    auto missing = prepare_keyframe(dir.path() / "nope.bmp", dir.path() / "x.jpg");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == ErrorCode::Io);
}

TEST_CASE("base64 matches RFC 4648 vectors", "[keyframes]") {
    const auto enc = [](std::string_view s) {
        return base64_encode(std::span<const unsigned char>(reinterpret_cast<const unsigned char*>(s.data()),  // NOLINT
                                                            s.size()));
    };
    CHECK(enc("").empty());
    CHECK(enc("f") == "Zg==");
    CHECK(enc("fo") == "Zm8=");
    CHECK(enc("foo") == "Zm9v");
    CHECK(enc("foob") == "Zm9vYg==");
    CHECK(enc("fooba") == "Zm9vYmE=");
    CHECK(enc("foobar") == "Zm9vYmFy");
    test::TempDir dir;
    test::write_file(dir.path() / "a.bin", "foobar");
    CHECK(file_to_base64(dir.path() / "a.bin").value() == "Zm9vYmFy");
    CHECK_FALSE(file_to_base64(dir.path() / "none.bin").has_value());
}
