#include "core/Keyframes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace tc {

namespace {
constexpr double kOneKeyframeBelowS = 4.0;
constexpr double kTwoKeyframesBelowS = 12.0;
constexpr double kSearchRadiusS = 0.5;
constexpr int kJpegQuality = 85;
}  // namespace

std::vector<double> pick_keyframe_times(std::span<const FrameStats> frames, const SceneRange& scene) {
    const double length = scene.end_s - scene.start_s;
    int count = 3;
    if (length < kOneKeyframeBelowS) {
        count = 1;
    } else if (length < kTwoKeyframesBelowS) {
        count = 2;
    }
    std::vector<double> times;
    for (int i = 0; i < count; ++i) {
        const double target = scene.start_s + length * (i + 1) / (count + 1);
        const FrameStats* best = nullptr;
        for (const auto& f : frames) {
            const double distance = std::abs(f.time_s - target);
            if (f.time_s < scene.start_s || f.time_s >= scene.end_s || distance > kSearchRadiusS) {
                continue;
            }
            // Sharpest wins; among equally sharp frames the one closest to the target.
            if (best == nullptr || f.sharpness > best->sharpness ||
                (f.sharpness == best->sharpness && distance < std::abs(best->time_s - target))) {
                best = &f;
            }
        }
        const double t = best != nullptr ? best->time_s : target;
        if (times.empty() || std::abs(times.back() - t) > 1e-6) {  // NOLINT
            times.push_back(t);
        }
    }
    return times;
}

Result<PreparedImage> prepare_keyframe(const std::filesystem::path& input, const std::filesystem::path& output) {
    const cv::Mat image = cv::imread(input.string(), cv::IMREAD_COLOR);
    if (image.empty()) {
        return make_error(ErrorCode::Io, "Gambar keyframe " + input.filename().string() + " tidak bisa dibaca.");
    }
    cv::Mat resized = image;
    const int long_side = std::max(image.cols, image.rows);
    if (long_side > kLlmImageLongSide) {
        const double scale = static_cast<double>(kLlmImageLongSide) / long_side;
        cv::resize(image, resized, cv::Size(), scale, scale, cv::INTER_AREA);
    }
    const std::vector<int> params = {cv::IMWRITE_JPEG_QUALITY, kJpegQuality};
    if (!cv::imwrite(output.string(), resized, params)) {
        return make_error(ErrorCode::Io, "Keyframe " + output.filename().string() + " tidak bisa disimpan.");
    }
    // Sharpness at the analysis size so the blur thresholds apply to keyframes too.
    cv::Mat gray;
    cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    const FrameSize size = analysis_frame_size(image.cols, image.rows);
    cv::Mat small;
    cv::resize(gray, small, cv::Size(size.width, size.height), 0, 0, cv::INTER_AREA);
    const double sharpness = laplacian_variance(std::span<const std::uint8_t>(small.ptr<std::uint8_t>(), small.total()),
                                                small.cols, small.rows);
    return PreparedImage{sharpness, resized.cols, resized.rows};
}

std::string base64_encode(std::span<const unsigned char> bytes) {
    static constexpr std::array<char, 64> kAlphabet = {
        // NOLINT
        'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V',
        'W', 'X', 'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r',
        's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/'};
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::uint32_t b0 = bytes[i];
        const std::uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0U;
        const std::uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0U;
        const std::uint32_t triple = (b0 << 16U) | (b1 << 8U) | b2;           // NOLINT
        out += kAlphabet[(triple >> 18U) & 63U];                              // NOLINT
        out += kAlphabet[(triple >> 12U) & 63U];                              // NOLINT
        out += i + 1 < bytes.size() ? kAlphabet[(triple >> 6U) & 63U] : '=';  // NOLINT
        out += i + 2 < bytes.size() ? kAlphabet[triple & 63U] : '=';          // NOLINT
    }
    return out;
}

Result<std::string> file_to_base64(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return make_error(ErrorCode::Io, "File " + file.filename().string() + " tidak bisa dibaca.");
    }
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return base64_encode(bytes);
}

}  // namespace tc
