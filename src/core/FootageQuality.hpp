#pragma once

#include <span>
#include <vector>

#include "core/FrameAnalysis.hpp"
#include "core/Models.hpp"
#include "core/SceneDetector.hpp"

namespace tc {

// Thresholds for the footage checks (see "Saran pengambilan footage" in docs/DESIGN.md).
// Image values are measured on analysis frames (kAnalysisLongSide px, gray).
struct QualityThresholds {
    double shake_minor{1.0};  // jitter, % of frame width per frame step
    double shake_major{2.0};
    double blur_minor{30.0};  // variance of Laplacian
    double blur_major{10.0};
    double dark_mean{45.0};  // mean luma below this ...
    double dark_fraction{0.4};
    double dark_mean_major{25.0};
    double bright_mean{205.0};  // mean luma above this ...
    double bright_fraction{0.3};
    double bright_fraction_major{0.6};
    double too_short_s{3.0};
    double wind_minor{0.3};  // share of windy audio windows
    double wind_major{0.6};
    double noise_minor{0.5};      // share of loud broadband-noise windows (waves, waterfall)
    double clipping_minor{0.05};  // share of windows with clipped samples
    double clipping_major{0.2};
};

// Shaky, blurry, too dark / too bright for the frames inside `range`.
std::vector<models::QualityIssue> assess_video(std::span<const FrameStats> frames_all, const SceneRange& range,
                                               int frame_width, const QualityThresholds& t = {});

// One half-second window of 16 kHz mono audio.
struct AudioWindow {
    double start_s{0.0};
    double rms_db{-120.0};
    double low_ratio{0.0};  // share of the energy below ~200 Hz (wind rumble)
    double flatness{0.0};   // spectral flatness 0..1 (broadband noise such as waves is high)
    int clipped_runs{0};    // runs of >= 3 samples at full scale
};

constexpr double kAudioWindowS = 0.5;
std::vector<AudioWindow> analyze_audio(std::span<const float> samples, int sample_rate = 16000);

std::vector<models::QualityIssue> assess_audio(std::span<const AudioWindow> windows, const SceneRange& range,
                                               const QualityThresholds& t = {});

// Clip-wide checks: shorter than t.too_short_s, recorded vertically.
std::vector<models::QualityIssue> assess_clip(const models::Clip& clip, const QualityThresholds& t = {});

}  // namespace tc
