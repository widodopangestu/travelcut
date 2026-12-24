#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/FrameAnalysis.hpp"
#include "core/SceneDetector.hpp"

namespace tc {

constexpr int kLlmImageLongSide = 768;

// Times of 1–3 keyframes for a scene (1 below 4 s, 2 below 12 s, else 3): evenly spread
// positions, each moved to the sharpest analysed frame within half a second.
std::vector<double> pick_keyframe_times(std::span<const FrameStats> frames, const SceneRange& scene);

struct PreparedImage {
    double sharpness{0.0};  // variance of the Laplacian at analysis size (comparable with FrameStats)
    int width{0};
    int height{0};
};

// Reads `input` (a BMP from ffmpeg: always readable by OpenCV, no codec needed), shrinks it to at most
// kLlmImageLongSide on the long side and writes it as JPEG to `output`.
Result<PreparedImage> prepare_keyframe(const std::filesystem::path& input, const std::filesystem::path& output);

std::string base64_encode(std::span<const unsigned char> bytes);
Result<std::string> file_to_base64(const std::filesystem::path& file);

}  // namespace tc
