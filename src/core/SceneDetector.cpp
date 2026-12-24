#include "core/SceneDetector.hpp"

#include <algorithm>
#include <cmath>

namespace tc {

namespace {
constexpr std::size_t kAverageWindow = 6;
constexpr double kMinAverage = 0.02;
}  // namespace

std::vector<SceneRange> detect_scenes(const std::vector<FrameStats>& frames, double duration_s,
                                      const SceneDetectOptions& options) {
    std::vector<double> cuts;
    for (std::size_t i = 1; i < frames.size(); ++i) {
        const auto& f = frames[i];
        double average = 0.0;
        std::size_t count = 0;
        for (std::size_t j = i > kAverageWindow ? i - kAverageWindow : 1; j < i; ++j) {
            average += frames[j].cut_score;
            ++count;
        }
        average = count > 0 ? average / static_cast<double>(count) : 0.0;
        if (f.cut_score > options.cut_threshold && f.cut_score > options.cut_ratio * std::max(average, kMinAverage)) {
            const double last = cuts.empty() ? 0.0 : cuts.back();
            if (f.time_s - last >= options.min_scene_s && duration_s - f.time_s >= options.min_scene_s) {
                cuts.push_back(f.time_s);
            }
        }
    }
    std::vector<SceneRange> scenes;
    double start = 0.0;
    cuts.push_back(duration_s);
    for (const double end : cuts) {
        const double length = end - start;
        const auto parts = std::max(1, static_cast<int>(std::ceil(length / options.max_scene_s)));
        for (int p = 0; p < parts; ++p) {
            const double a = start + length * p / parts;
            const double b = p + 1 == parts ? end : start + length * (p + 1) / parts;
            scenes.push_back(SceneRange{a, b});
        }
        start = end;
    }
    return scenes;
}

}  // namespace tc
