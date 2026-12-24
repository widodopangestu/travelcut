#include "core/ColorMatch.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <tuple>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "core/Document.hpp"
#include "core/Hash.hpp"
#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr int kDark = 12;          // pixels at or below this (all channels) count as crushed black
constexpr int kBright = 245;       // at or above (all channels) as blown out
constexpr double kMinShare = 0.1;  // fewer usable pixels than this share: use them all
constexpr int kAnalysisWidth = 320;
constexpr double kMinStd = 1.0;
constexpr double kIdentityTolerance = 0.005;
constexpr double kMaxLevel = 255.0;

double clamp_level(double v) {
    return std::clamp(v, 0.0, kMaxLevel);
}

}  // namespace

ColorStats image_color_stats(const cv::Mat& bgr) {
    ColorStats out;
    if (bgr.empty() || bgr.channels() != 3) {
        return out;
    }
    cv::Mat small = bgr;
    if (bgr.cols > kAnalysisWidth) {
        cv::resize(bgr, small, cv::Size(kAnalysisWidth, bgr.rows * kAnalysisWidth / bgr.cols), 0, 0, cv::INTER_AREA);
    }
    cv::Mat low;
    cv::Mat high;
    cv::inRange(small, cv::Scalar(0, 0, 0), cv::Scalar(kDark, kDark, kDark), low);
    cv::inRange(small, cv::Scalar(kBright, kBright, kBright), cv::Scalar(kMaxLevel, kMaxLevel, kMaxLevel), high);
    cv::Mat mask = ~(low | high);
    auto usable = static_cast<double>(cv::countNonZero(mask));
    if (usable < kMinShare * static_cast<double>(small.total())) {
        mask = cv::Mat(small.size(), CV_8U, cv::Scalar(kMaxLevel));
        usable = static_cast<double>(small.total());
    }
    cv::Scalar mean;
    cv::Scalar stddev;
    cv::meanStdDev(small, mean, stddev, mask);
    for (int c = 0; c < 3; ++c) {
        out.mean[static_cast<std::size_t>(c)] = mean[2 - c];  // BGR -> RGB
        out.stddev[static_cast<std::size_t>(c)] = stddev[2 - c];
    }
    out.pixels = usable;
    return out;
}

ColorStats pool_color_stats(const std::vector<ColorStats>& parts) {
    ColorStats out;
    double total = 0.0;
    std::vector<double> sum(3, 0.0);
    std::vector<double> sum_sq(3, 0.0);
    for (const auto& p : parts) {
        total += p.pixels;
        for (std::size_t c = 0; c < 3; ++c) {
            sum[c] += p.mean[c] * p.pixels;
            sum_sq[c] += (p.stddev[c] * p.stddev[c] + p.mean[c] * p.mean[c]) * p.pixels;
        }
    }
    if (total <= 0.0) {
        return out;
    }
    for (std::size_t c = 0; c < 3; ++c) {
        out.mean[c] = sum[c] / total;
        out.stddev[c] = std::sqrt(std::max(0.0, sum_sq[c] / total - out.mean[c] * out.mean[c]));
    }
    out.pixels = total;
    return out;
}

void color_correction(const ColorStats& source, const ColorStats& reference, models::DeviceColor& out) {
    out.gain.assign(3, 1.0);
    out.offset.assign(3, 0.0);
    for (std::size_t c = 0; c < 3; ++c) {
        const double gain =
            std::clamp(reference.stddev[c] / std::max(kMinStd, source.stddev[c]), kMinColorGain, kMaxColorGain);
        out.gain[c] = gain;
        out.offset[c] = reference.mean[c] - gain * source.mean[c];
    }
}

std::string default_reference_device(const std::vector<models::DeviceColor>& devices) {
    const auto best = std::ranges::max_element(devices, [](const auto& a, const auto& b) {
        // More footage, then more clips; on a tie the alphabetically first name wins.
        return std::tuple(a.footage_s, a.clips, std::string_view(b.device)) <
               std::tuple(b.footage_s, b.clips, std::string_view(a.device));
    });
    return best == devices.end() ? std::string() : best->device;
}

const models::DeviceColor* device_color(const models::ColorMatch& match, std::string_view device) {
    const auto it = std::ranges::find_if(match.devices, [&](const auto& d) { return d.device == device; });
    return it == match.devices.end() ? nullptr : &*it;
}

void compute_color_corrections(models::ColorMatch& match) {
    const auto* ref = device_color(match, match.reference_device);
    ColorStats reference;
    if (ref != nullptr) {
        reference.mean = ref->mean;
        reference.stddev = ref->stddev;
    }
    for (auto& d : match.devices) {
        if (ref == nullptr || d.device == match.reference_device || d.frames == 0) {
            d.gain.assign(3, 1.0);
            d.offset.assign(3, 0.0);
            continue;
        }
        ColorStats source;
        source.mean = d.mean;
        source.stddev = d.stddev;
        color_correction(source, reference, d);
    }
}

std::vector<DeviceFrames> frames_per_device(const models::ClipList& clips, const models::SceneList& scenes,
                                            const fs::path& project_dir, std::size_t per_device) {
    std::map<std::string, DeviceFrames> by_device;
    std::map<std::string, std::string> device_of;
    for (const auto& c : clips.clips) {
        auto& d = by_device[c.device];
        d.device = c.device;
        ++d.clips;
        d.footage_s += c.duration_s;
        device_of[c.id] = c.device;
    }
    for (const auto& scene : scenes.scenes) {
        const auto it = device_of.find(scene.clip_id);
        if (it == device_of.end()) {
            continue;
        }
        for (const auto& k : scene.keyframes) {
            if (!k.blurry && !k.path.empty()) {
                by_device[it->second].frames.push_back(project_dir / k.path);
            }
        }
    }
    std::vector<DeviceFrames> out;
    for (auto& [name, d] : by_device) {
        if (d.frames.size() > per_device && per_device > 0) {
            std::vector<fs::path> spread;
            for (std::size_t i = 0; i < per_device; ++i) {
                spread.push_back(d.frames[i * d.frames.size() / per_device]);
            }
            d.frames = std::move(spread);
        }
        out.push_back(std::move(d));
    }
    return out;
}

models::ColorMatch measure_color_match(const std::vector<DeviceFrames>& devices,
                                       const std::optional<models::ColorMatch>& previous) {
    models::ColorMatch match;
    if (previous) {
        match.enabled = previous->enabled;
    }
    for (const auto& input : devices) {
        models::DeviceColor d;
        d.device = input.device;
        d.clips = input.clips;
        d.footage_s = input.footage_s;
        std::vector<ColorStats> parts;
        for (const auto& file : input.frames) {
            const cv::Mat image = cv::imread(file.string(), cv::IMREAD_COLOR);
            if (image.empty()) {
                continue;
            }
            parts.push_back(image_color_stats(image));
        }
        const auto pooled = pool_color_stats(parts);
        d.frames = static_cast<int>(parts.size());
        d.mean = pooled.mean;
        d.stddev = pooled.stddev;
        match.devices.push_back(std::move(d));
    }
    if (previous && previous->reference_chosen && device_color(match, previous->reference_device) != nullptr) {
        match.reference_device = previous->reference_device;
        match.reference_chosen = true;
    } else {
        match.reference_device = default_reference_device(match.devices);
    }
    compute_color_corrections(match);
    match.measured_at = now_iso8601_utc();
    return match;
}

namespace {

std::string keyframes_hash(const models::ClipList& clips, const models::SceneList& scenes) {
    std::string key;
    for (const auto& c : clips.clips) {
        key += c.id + '|' + c.device + '\n';
    }
    for (const auto& s : scenes.scenes) {
        for (const auto& k : s.keyframes) {
            key += s.clip_id + '|' + k.path + (k.blurry ? "|b" : "") + '\n';
        }
    }
    return fingerprint(key);
}

fs::path color_match_file(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<models::ColorMatch>::file_name);
}

}  // namespace

Result<models::ColorMatch> ensure_color_match(const Paths& paths, const std::string& project, bool remeasure) {
    const auto file = color_match_file(paths, project);
    std::optional<models::ColorMatch> previous;
    if (auto loaded = load_document<models::ColorMatch>(file)) {
        previous = std::move(*loaded);
    } else if (loaded.error().code != ErrorCode::NotFound) {
        return tl::unexpected(loaded.error());
    }
    auto clips = load_document<models::ClipList>(
        paths.project_file(project, models::DocumentTraits<models::ClipList>::file_name));
    auto scenes = load_document<models::SceneList>(
        paths.project_file(project, models::DocumentTraits<models::SceneList>::file_name));
    if (!clips || !scenes) {
        models::ColorMatch empty;
        if (previous) {
            empty.enabled = previous->enabled;
        }
        return empty;
    }
    const auto hash = keyframes_hash(*clips, *scenes);
    if (previous && previous->keyframes_hash == hash && !remeasure) {
        return std::move(*previous);
    }
    auto match = measure_color_match(frames_per_device(*clips, *scenes, paths.project_dir(project)), previous);
    match.keyframes_hash = hash;
    if (auto saved = save_document(file, match); !saved) {
        return tl::unexpected(saved.error());
    }
    return match;
}

Result<models::ColorMatch> update_color_match(const Paths& paths, const std::string& project,
                                              std::optional<bool> enabled,
                                              const std::optional<std::string>& reference_device) {
    auto match = ensure_color_match(paths, project);
    if (!match) {
        return match;
    }
    if (enabled) {
        match->enabled = *enabled;
    }
    if (reference_device) {
        if (device_color(*match, *reference_device) == nullptr) {
            return make_error(ErrorCode::NotFound,
                              "Kamera \"" + *reference_device + "\" tidak ada di footage proyek ini.");
        }
        match->reference_device = *reference_device;
        match->reference_chosen = true;
        compute_color_corrections(*match);
    }
    if (auto saved = save_document(color_match_file(paths, project), *match); !saved) {
        return tl::unexpected(saved.error());
    }
    return match;
}

bool color_match_active(const models::ColorMatch& match) {
    return match.enabled && match.devices.size() > 1;
}

std::string color_fix_filter(const models::DeviceColor& device) {
    bool identity = true;
    for (std::size_t c = 0; c < 3; ++c) {
        identity = identity && std::abs(device.gain[c] - 1.0) < kIdentityTolerance &&
                   std::abs(device.offset[c]) < kMaxLevel * kIdentityTolerance;
    }
    if (identity) {
        return "";
    }
    const auto channel = [&](std::size_t c) {
        return std::format("clip(val*{:.4f}{:+.3f},0,255)", device.gain[c], device.offset[c]);
    };
    return std::format("lutrgb=r='{}':g='{}':b='{}'", channel(0), channel(1), channel(2));
}

cv::Mat apply_color_fix(const cv::Mat& bgr, const models::DeviceColor& device) {
    cv::Mat lut(1, 256, CV_8UC3);    // NOLINT(readability-magic-numbers)
    for (int v = 0; v < 256; ++v) {  // NOLINT(readability-magic-numbers)
        auto& px = lut.at<cv::Vec3b>(0, v);
        for (std::size_t c = 0; c < 3; ++c) {
            const double out = clamp_level(device.gain[c] * v + device.offset[c]);
            px[static_cast<int>(2 - c)] = static_cast<unsigned char>(std::lround(out));  // RGB -> BGR
        }
    }
    cv::Mat out;
    cv::LUT(bgr, lut, out);
    return out;
}

}  // namespace tc
