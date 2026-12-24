#pragma once

#include <vector>

#include "core/FrameAnalysis.hpp"

namespace tc {

struct SceneRange {
    double start_s{0.0};
    double end_s{0.0};
};

struct SceneDetectOptions {
    double cut_threshold{0.35};  // cut_score above this ...
    double cut_ratio{3.0};       // ... and this many times the recent average (ignores fast pans)
    double min_scene_s{1.0};     // shorter pieces are merged into the previous scene
    double max_scene_s{30.0};    // longer scenes are split evenly (one description per ~30 s)
};

// Splits a clip into scenes from the per-frame cut scores. Always returns at least one scene
// covering [0, duration_s].
std::vector<SceneRange> detect_scenes(const std::vector<FrameStats>& frames, double duration_s,
                                      const SceneDetectOptions& options = {});

}  // namespace tc
