#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace cv {
class Mat;  // OpenCV stays out of this header: the CLI does not link it
}  // namespace cv

namespace tc {

// Colour of one picture: mean and spread per RGB channel (0-255) over the pixels that are
// neither crushed black nor blown out, plus how many pixels that was.
struct ColorStats {
    std::vector<double> mean{0.0, 0.0, 0.0};  // R, G, B
    std::vector<double> stddev{0.0, 0.0, 0.0};
    double pixels{0.0};
};

ColorStats image_color_stats(const cv::Mat& bgr);

// Pools the stats of several pictures (weighted by their pixels).
ColorStats pool_color_stats(const std::vector<ColorStats>& parts);

constexpr double kMinColorGain = 0.75;
constexpr double kMaxColorGain = 1.33;

// Per-channel correction that maps `source` onto `reference` (mean and spread):
// out = gain * in + offset, gain clamped to [kMinColorGain, kMaxColorGain].
void color_correction(const ColorStats& source, const ColorStats& reference, models::DeviceColor& out);

// The camera with the most footage (ties: more clips, then the name).
std::string default_reference_device(const std::vector<models::DeviceColor>& devices);

// Fills gain/offset of every device towards `match.reference_device` (the reference itself and
// unknown references get no correction).
void compute_color_corrections(models::ColorMatch& match);

// Per-device input for a measurement: the keyframes (absolute paths) of each camera's clips.
struct DeviceFrames {
    std::string device;
    int clips{0};
    double footage_s{0.0};
    std::vector<std::filesystem::path> frames;
};

// Groups the sharp keyframes of scenes.json by the camera of their clip, at most `per_device`
// evenly spread frames per camera.
std::vector<DeviceFrames> frames_per_device(const models::ClipList& clips, const models::SceneList& scenes,
                                            const std::filesystem::path& project_dir, std::size_t per_device = 40);

// Measures every camera and computes the corrections. Keeps the previous reference when the
// user chose it and that camera is still there. Unreadable frames are skipped.
models::ColorMatch measure_color_match(const std::vector<DeviceFrames>& devices,
                                       const std::optional<models::ColorMatch>& previous);

// color_match.json of the project, measured again when the keyframes changed (or `remeasure`).
// Without scenes.json (analysis not run) the result has no devices and corrects nothing.
Result<models::ColorMatch> ensure_color_match(const Paths& paths, const std::string& project, bool remeasure = false);

// Saves the user's choices (switched on/off, reference camera) and recomputes the corrections.
Result<models::ColorMatch> update_color_match(const Paths& paths, const std::string& project,
                                              std::optional<bool> enabled,
                                              const std::optional<std::string>& reference_device);

// True when there is anything to correct (two cameras or more, switched on).
bool color_match_active(const models::ColorMatch& match);

const models::DeviceColor* device_color(const models::ColorMatch& match, std::string_view device);

// ffmpeg filter for a device's correction ("lutrgb=..."), empty when it changes nothing.
std::string color_fix_filter(const models::DeviceColor& device);

// The same correction applied to a picture (previews).
cv::Mat apply_color_fix(const cv::Mat& bgr, const models::DeviceColor& device);

}  // namespace tc
