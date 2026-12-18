#include "core/FootageQuality.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

#include <opencv2/core.hpp>

namespace tc {

namespace {

using models::IssueSeverity;
using models::IssueType;
using models::QualityIssue;

constexpr double kMinMotionConfidence = 0.2;
constexpr std::size_t kSmoothRadius = 2;  // moving average over 5 motion steps
constexpr std::size_t kMinMotionSteps = 6;
constexpr double kLowCutHz = 200.0;
constexpr double kClipLevel = 0.989;
constexpr int kClipRun = 3;
constexpr int kFftSize = 512;
constexpr double kWindDb = -40.0;
constexpr double kWindRatio = 0.65;
constexpr double kNoiseDb = -30.0;
constexpr double kNoiseFlatness = 0.35;
constexpr double kSilenceDb = -120.0;
constexpr double kPercent = 100.0;

double median(std::vector<double> v) {
    if (v.empty()) {
        return 0.0;
    }
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::ranges::nth_element(v, mid);
    return *mid;
}

std::span<const FrameStats> frames_in(std::span<const FrameStats> frames, const SceneRange& range) {
    const auto first = std::ranges::find_if(frames, [&](const FrameStats& f) { return f.time_s >= range.start_s; });
    const auto last =
        std::ranges::find_if(first, frames.end(), [&](const FrameStats& f) { return f.time_s >= range.end_s; });
    return {first, last};
}

QualityIssue issue(IssueType type, IssueSeverity severity, double value, std::string detail) {
    return QualityIssue{type, severity, value, std::move(detail)};
}

// Jitter: how much the frame-to-frame camera motion deviates from its own moving average.
// Smooth pans move a lot but evenly; hand shake changes direction every few frames.
double shake_jitter(std::span<const FrameStats> frames, int frame_width) {
    std::vector<std::pair<double, double>> motion;
    for (std::size_t i = 1; i < frames.size(); ++i) {  // the first frame's motion points across a cut
        motion.emplace_back(frames[i].dx, frames[i].dy);
        if (frames[i].motion_confidence < kMinMotionConfidence) {
            motion.back() = {std::nan(""), std::nan("")};
        }
    }
    std::vector<double> residuals;
    for (std::size_t i = 0; i < motion.size(); ++i) {
        if (std::isnan(motion[i].first)) {
            continue;
        }
        double ax = 0.0;
        double ay = 0.0;
        std::size_t n = 0;
        for (std::size_t j = i > kSmoothRadius ? i - kSmoothRadius : 0; j <= i + kSmoothRadius && j < motion.size();
             ++j) {
            if (!std::isnan(motion[j].first)) {
                ax += motion[j].first;
                ay += motion[j].second;
                ++n;
            }
        }
        const double rx = motion[i].first - ax / static_cast<double>(n);
        const double ry = motion[i].second - ay / static_cast<double>(n);
        residuals.push_back(std::hypot(rx, ry));
    }
    if (residuals.size() < kMinMotionSteps) {
        return 0.0;
    }
    // Median: a moving object or a flash can fool the motion estimate for a frame or two;
    // real shake is there all the time.
    return median(std::move(residuals)) / frame_width * kPercent;
}

// Second-order low-pass (RBJ biquad) used to measure energy below kLowCutHz.
struct BiquadCoefficients {
    double b0, b1, b2, a1, a2;
};

BiquadCoefficients butterworth_low_pass(double cutoff_hz, double sample_rate) {
    const double w0 = 2.0 * std::numbers::pi * cutoff_hz / sample_rate;
    const double q = 1.0 / std::numbers::sqrt2;
    const double alpha = std::sin(w0) / (2.0 * q);
    const double cosw = std::cos(w0);
    const double a0 = 1.0 + alpha;
    const double b0 = (1.0 - cosw) / 2.0 / a0;
    return {b0, (1.0 - cosw) / a0, b0, -2.0 * cosw / a0, (1.0 - alpha) / a0};
}

// Second-order Butterworth low-pass (RBJ biquad) used to measure energy below kLowCutHz.
class LowPass {
public:
    LowPass(double cutoff_hz, double sample_rate) : c_(butterworth_low_pass(cutoff_hz, sample_rate)) {}
    double operator()(double x) {
        const double y = c_.b0 * x + c_.b1 * x1_ + c_.b2 * x2_ - c_.a1 * y1_ - c_.a2 * y2_;
        x2_ = x1_;
        x1_ = x;
        y2_ = y1_;
        y1_ = y;
        return y;
    }

private:
    BiquadCoefficients c_;
    double x1_{0}, x2_{0}, y1_{0}, y2_{0};
};

double spectral_flatness(std::span<const float> samples) {
    if (samples.size() < static_cast<std::size_t>(kFftSize)) {
        return 0.0;
    }
    double total = 0.0;
    int frames = 0;
    cv::Mat in(1, kFftSize, CV_32F);
    cv::Mat out;
    for (std::size_t start = 0; start + kFftSize <= samples.size(); start += kFftSize) {
        for (int i = 0; i < kFftSize; ++i) {
            const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / (kFftSize - 1));
            in.at<float>(0, i) = static_cast<float>(samples[start + static_cast<std::size_t>(i)] * hann);
        }
        cv::dft(in, out, cv::DFT_COMPLEX_OUTPUT);
        double log_sum = 0.0;
        double sum = 0.0;
        constexpr int kBins = kFftSize / 2;
        for (int k = 1; k <= kBins; ++k) {  // skip DC
            const auto c = out.at<cv::Vec2f>(0, k);
            const double power = static_cast<double>(c[0]) * c[0] + static_cast<double>(c[1]) * c[1] + 1e-12;
            log_sum += std::log(power);
            sum += power;
        }
        total += std::exp(log_sum / kBins) / (sum / kBins);
        ++frames;
    }
    return total / frames;
}

double share(std::span<const AudioWindow> windows, const SceneRange& range, auto predicate, std::size_t& count) {
    std::size_t hits = 0;
    count = 0;
    for (const auto& w : windows) {
        if (w.start_s + kAudioWindowS / 2 < range.start_s || w.start_s + kAudioWindowS / 2 >= range.end_s) {
            continue;
        }
        ++count;
        if (predicate(w)) {
            ++hits;
        }
    }
    return count == 0 ? 0.0 : static_cast<double>(hits) / static_cast<double>(count);
}

}  // namespace

std::vector<QualityIssue> assess_video(std::span<const FrameStats> frames_all, const SceneRange& range, int frame_width,
                                       const QualityThresholds& t) {
    std::vector<QualityIssue> issues;
    const auto frames = frames_in(frames_all, range);
    if (frames.empty()) {
        return issues;
    }
    const double jitter = shake_jitter(frames, frame_width);
    if (jitter >= t.shake_minor) {
        issues.push_back(issue(IssueType::Shaky, jitter >= t.shake_major ? IssueSeverity::Major : IssueSeverity::Minor,
                               jitter, "Gambar goyang; pegang kamera dengan dua tangan atau pakai gimbal."));
    }
    std::vector<double> sharpness;
    std::vector<double> luma;
    std::vector<double> dark;
    std::vector<double> bright;
    for (const auto& f : frames) {
        sharpness.push_back(f.sharpness);
        luma.push_back(f.mean_luma);
        dark.push_back(f.dark_fraction);
        bright.push_back(f.bright_fraction);
    }
    const double sharp = median(sharpness);
    const double mean = median(luma);
    // In very dark footage edges are faint anyway; the darkness is the problem to report.
    if (sharp < t.blur_minor && mean >= t.dark_mean) {
        issues.push_back(issue(IssueType::Blurry, sharp < t.blur_major ? IssueSeverity::Major : IssueSeverity::Minor,
                               sharp, "Gambar kurang tajam; bersihkan lensa dan tunggu fokus sebelum merekam."));
    }
    const double dark_share = median(dark);
    const double bright_share = median(bright);
    if (mean < t.dark_mean && dark_share >= t.dark_fraction) {
        issues.push_back(issue(IssueType::TooDark,
                               mean < t.dark_mean_major ? IssueSeverity::Major : IssueSeverity::Minor, mean,
                               "Gambar terlalu gelap; rekam menghadap cahaya atau tambah lampu."));
    } else if (mean > t.bright_mean && bright_share >= t.bright_fraction) {
        issues.push_back(issue(IssueType::TooBright,
                               bright_share >= t.bright_fraction_major ? IssueSeverity::Major : IssueSeverity::Minor,
                               mean, "Gambar terlalu terang; jangan langsung menghadap matahari, kunci eksposur."));
    }
    return issues;
}

std::vector<AudioWindow> analyze_audio(std::span<const float> samples, int sample_rate) {
    std::vector<AudioWindow> windows;
    const auto size = static_cast<std::size_t>(kAudioWindowS * sample_rate);
    LowPass low(kLowCutHz, sample_rate);
    for (std::size_t start = 0; start + size / 2 <= samples.size() && size > 0; start += size) {
        const auto part = samples.subspan(start, std::min(size, samples.size() - start));
        AudioWindow w;
        w.start_s = static_cast<double>(start) / sample_rate;
        double energy = 0.0;
        double low_energy = 0.0;
        int run = 0;
        for (const float x : part) {
            energy += static_cast<double>(x) * x;
            const double l = low(x);
            low_energy += l * l;
            if (std::abs(x) >= kClipLevel) {
                if (++run == kClipRun) {
                    ++w.clipped_runs;
                }
            } else {
                run = 0;
            }
        }
        const double rms = std::sqrt(energy / static_cast<double>(part.size()));
        w.rms_db = rms > 0.0 ? 20.0 * std::log10(rms) : kSilenceDb;
        w.low_ratio = energy > 0.0 ? std::min(1.0, low_energy / energy) : 0.0;
        w.flatness = spectral_flatness(part);
        windows.push_back(w);
    }
    return windows;
}

std::vector<QualityIssue> assess_audio(std::span<const AudioWindow> windows, const SceneRange& range,
                                       const QualityThresholds& t) {
    std::vector<QualityIssue> issues;
    std::size_t count = 0;
    const double wind = share(
        windows, range, [](const AudioWindow& w) { return w.rms_db > kWindDb && w.low_ratio > kWindRatio; }, count);
    if (count == 0) {
        return issues;
    }
    if (wind >= t.wind_minor) {
        issues.push_back(issue(IssueType::Wind, wind >= t.wind_major ? IssueSeverity::Major : IssueSeverity::Minor,
                               wind, "Suara angin; tutup mikrofon dengan windscreen atau berlindung dari angin."));
    }
    const double noise = share(
        windows, range,
        [](const AudioWindow& w) {
            return w.rms_db > kNoiseDb && w.flatness > kNoiseFlatness && w.low_ratio <= kWindRatio;
        },
        count);
    if (noise >= t.noise_minor) {
        issues.push_back(issue(IssueType::Noise, IssueSeverity::Minor, noise,
                               "Suara ombak/air terjun keras; ucapan mungkin sulit terdengar. Bicara lebih dekat ke "
                               "kamera."));
    }
    const double clipped = share(windows, range, [](const AudioWindow& w) { return w.clipped_runs > 0; }, count);
    if (clipped >= t.clipping_minor) {
        issues.push_back(issue(IssueType::AudioClipping,
                               clipped >= t.clipping_major ? IssueSeverity::Major : IssueSeverity::Minor, clipped,
                               "Audio pecah karena terlalu keras; jauhkan kamera dari sumber suara."));
    }
    return issues;
}

std::vector<QualityIssue> assess_clip(const models::Clip& clip, const QualityThresholds& t) {
    std::vector<QualityIssue> issues;
    if (clip.duration_s < t.too_short_s) {
        issues.push_back(
            issue(IssueType::TooShort, IssueSeverity::Minor, clip.duration_s,
                  std::format("Klip hanya {:.1f} detik; rekam minimal 5 detik per shot.", clip.duration_s)));
    }
    if (clip.height > clip.width) {  // width/height in clips.json are the displayed size
        issues.push_back(issue(IssueType::Vertical, IssueSeverity::Minor, 0.0,
                               "Direkam vertikal; cocok untuk Shorts, tapi untuk video utama rekam mendatar."));
    }
    return issues;
}

}  // namespace tc
