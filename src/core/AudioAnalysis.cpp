#include "core/AudioAnalysis.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

#include <opencv2/core.hpp>

namespace tc {

namespace {

constexpr int kFrame = 512;
constexpr double kHopSeconds = 0.01;
constexpr double kSilenceDb = -60.0;
constexpr double kQuietBelowLoudDb = 25.0;  // start/end: first and last frame within this of the loud level
constexpr double kEnergyLowDb = -40.0;
constexpr double kEnergyHighDb = -6.0;
constexpr double kVariationRangeDb = 12.0;
constexpr double kVoiceLowHz = 300.0;
constexpr double kVoiceHighHz = 3400.0;
constexpr double kMinBpm = 60.0;
constexpr double kMaxBpm = 200.0;
constexpr double kPreferredBpm = 120.0;
constexpr double kTempoOctaveWidth = 1.0;
constexpr double kSyllableLowHz = 3.0;
constexpr double kSyllableHighHz = 8.0;
constexpr double kModulationLowHz = 0.5;
constexpr double kModulationHighHz = 20.0;
constexpr double kSyllableShare = 0.4;  // a window "sings" when this share of modulation is syllabic
constexpr double kMinVoiceShare = 0.35;
constexpr double kMinTonal = 0.5;
constexpr double kEnvelopeFloorDb = 40.0;
constexpr double kSlopeDb = 1.0;  // a frame-to-frame change smaller than this is "steady"
// Sung syllables swell and fade at a similar pace; plucks and drum hits jump up in one frame and
// then decay for many frames. Rising frames per falling frame below this: not a voice.
constexpr double kMinRiseFall = 0.4;
constexpr double kVocalWindowS = 2.56;
constexpr double kPercentile = 0.95;

double to_db(double power) {
    return power > 1e-12 ? 10.0 * std::log10(power) : -120.0;
}

double clamp01(double v) {
    return std::clamp(v, 0.0, 1.0);
}

double percentile(std::vector<double> v, double p) {
    if (v.empty()) {
        return kSilenceDb;
    }
    const auto k = static_cast<std::size_t>(p * static_cast<double>(v.size() - 1));
    std::ranges::nth_element(v, v.begin() + static_cast<std::ptrdiff_t>(k));
    return v[k];
}

// Share of the modulation power of `env` (sampled at `rate`) between 3 and 8 Hz, the rhythm
// of syllables, compared with 0.5-20 Hz.
double syllabic_share(std::span<const double> env, double rate) {
    const auto n = static_cast<int>(env.size());
    cv::Mat in(1, n, CV_64F);
    const double mean = std::accumulate(env.begin(), env.end(), 0.0) / n;
    for (int i = 0; i < n; ++i) {
        in.at<double>(0, i) = env[static_cast<std::size_t>(i)] - mean;
    }
    cv::Mat spectrum;
    cv::dft(in, spectrum, cv::DFT_COMPLEX_OUTPUT);
    double syllable = 0.0;
    double total = 0.0;
    for (int k = 1; k < n / 2; ++k) {
        const double hz = k * rate / n;
        const auto c = spectrum.at<cv::Vec2d>(0, k);
        const double power = c[0] * c[0] + c[1] * c[1];
        if (hz >= kModulationLowHz && hz <= kModulationHighHz) {
            total += power;
        }
        if (hz >= kSyllableLowHz && hz <= kSyllableHighHz) {
            syllable += power;
        }
    }
    return total > 0.0 ? syllable / total : 0.0;
}

}  // namespace

AudioAnalyzer::AudioAnalyzer(int sample_rate)
    : rate_(sample_rate),
      hop_(std::max(1, static_cast<int>(std::lround(sample_rate * kHopSeconds)))),
      window_(kFrame),
      previous_magnitude_(kFrame / 2 + 1, 0.0F) {
    for (int i = 0; i < kFrame; ++i) {
        window_[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / (kFrame - 1)));
    }
}

void AudioAnalyzer::feed(std::span<const float> samples) {
    total_ += samples.size();
    pending_.insert(pending_.end(), samples.begin(), samples.end());
    std::size_t used = 0;
    while (pending_.size() - used >= static_cast<std::size_t>(kFrame)) {
        frame(std::span<const float>(pending_).subspan(used, kFrame));
        used += static_cast<std::size_t>(hop_);
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(used));
}

void AudioAnalyzer::frame(std::span<const float> samples) {
    double power = 0.0;
    float peak = 0.0F;
    cv::Mat in(1, kFrame, CV_32F);
    for (int i = 0; i < kFrame; ++i) {
        const float s = samples[static_cast<std::size_t>(i)];
        if (i < hop_) {
            power += static_cast<double>(s) * s;
            peak = std::max(peak, std::abs(s));
        }
        in.at<float>(0, i) = s * window_[static_cast<std::size_t>(i)];
    }
    level_db_.push_back(to_db(power / hop_));
    peak_.push_back(peak);

    cv::Mat spectrum;
    cv::dft(in, spectrum, cv::DFT_COMPLEX_OUTPUT);
    double flux = 0.0;
    double voice = 0.0;
    double all = 0.0;
    double log_sum = 0.0;
    double lin_sum = 0.0;
    int voice_bins = 0;
    for (int k = 0; k <= kFrame / 2; ++k) {
        const auto c = spectrum.at<cv::Vec2f>(0, k);
        const float magnitude = std::hypot(c[0], c[1]);
        const double hz = static_cast<double>(k) * rate_ / kFrame;
        const double p = static_cast<double>(magnitude) * magnitude;
        all += p;
        if (hz >= kVoiceLowHz && hz <= kVoiceHighHz) {
            voice += p;
            log_sum += std::log(p + 1e-12);
            lin_sum += p;
            ++voice_bins;
        }
        const double compressed = std::log1p(100.0 * magnitude);
        const double before = std::log1p(100.0 * previous_magnitude_[static_cast<std::size_t>(k)]);
        flux += std::max(0.0, compressed - before);
        previous_magnitude_[static_cast<std::size_t>(k)] = magnitude;
    }
    flux_.push_back(flux);
    voice_db_.push_back(to_db(voice));
    voice_power_.push_back(voice);
    total_power_.push_back(all);
    // Spectral flatness in the voice band: 1 = noise (drums), near 0 = tones (voice, instruments).
    const double flatness =
        voice_bins > 0 && lin_sum > 0.0 ? std::exp(log_sum / voice_bins) / (lin_sum / voice_bins) : 1.0;
    tonal_.push_back(1.0 - flatness);
}

AudioFeatures AudioAnalyzer::finish() {
    AudioFeatures out;
    out.duration_s = static_cast<double>(total_) / rate_;
    if (!pending_.empty() && level_db_.empty()) {  // shorter than one frame
        pending_.resize(kFrame, 0.0F);
        frame(pending_);
    }
    const auto frames = level_db_.size();
    if (frames == 0) {
        return out;
    }
    const double fps = static_cast<double>(rate_) / hop_;

    // Start and end: first and last frame near the loud part.
    const double loud = percentile(level_db_, kPercentile);
    const double threshold = std::max(kSilenceDb, loud - kQuietBelowLoudDb);
    std::size_t first = 0;
    while (first < frames && level_db_[first] < threshold) {
        ++first;
    }
    std::size_t last = frames;
    while (last > first && level_db_[last - 1] < threshold) {
        --last;
    }
    if (first >= last) {  // silence
        out.end_s = out.duration_s;
        out.waveform.assign(kWaveformPoints, 0.0);
        return out;
    }
    out.start_s = static_cast<double>(first) / fps;
    out.end_s = std::min(out.duration_s, static_cast<double>(last) / fps + kFrame / static_cast<double>(rate_));

    // Energy over the audible part; variation of 1-second levels.
    double sum = 0.0;
    for (std::size_t i = first; i < last; ++i) {
        sum += level_db_[i];
    }
    const double mean_db = sum / static_cast<double>(last - first);
    out.energy = clamp01((mean_db - kEnergyLowDb) / (kEnergyHighDb - kEnergyLowDb));
    const auto second = static_cast<std::size_t>(fps);
    std::vector<double> seconds;
    for (std::size_t i = first; i + second <= last; i += second) {
        double p = 0.0;
        for (std::size_t j = i; j < i + second; ++j) {
            p += std::pow(10.0, level_db_[j] / 10.0);
        }
        seconds.push_back(to_db(p / static_cast<double>(second)));
    }
    if (seconds.size() > 1) {
        const double m = std::accumulate(seconds.begin(), seconds.end(), 0.0) / static_cast<double>(seconds.size());
        double var = 0.0;
        for (const double s : seconds) {
            var += (s - m) * (s - m);
        }
        out.energy_variation = clamp01(std::sqrt(var / static_cast<double>(seconds.size())) / kVariationRangeDb);
    }

    // Tempo.
    const auto [bpm, confidence] = estimate_tempo(std::span<const double>(flux_).subspan(first, last - first), fps);
    out.bpm_confidence = confidence;
    if (confidence >= kMinBpmConfidence) {
        out.bpm = std::round(bpm * 10.0) / 10.0;
    }

    // Singing: windows where the voice band dominates, is tonal, and moves at syllable speed.
    const auto window = static_cast<std::size_t>(kVocalWindowS * fps);
    int windows = 0;
    int singing = 0;
    for (std::size_t i = first; i + window <= last; i += window / 2) {
        // Weighted by power, so the quiet gaps between syllables do not count.
        double voice = 0.0;
        double all = 0.0;
        double tonal = 0.0;
        double top = -120.0;
        for (std::size_t j = i; j < i + window; ++j) {
            voice += voice_power_[j];
            all += total_power_[j];
            tonal += tonal_[j] * voice_power_[j];
            top = std::max(top, voice_db_[j]);
        }
        const double share = all > 0.0 ? voice / all : 0.0;
        tonal = voice > 0.0 ? tonal / voice : 0.0;
        // The voice-band level, floored 40 dB under its peak so silent gaps do not dominate.
        std::vector<double> envelope(voice_db_.begin() + static_cast<std::ptrdiff_t>(i),
                                     voice_db_.begin() + static_cast<std::ptrdiff_t>(i + window));
        for (auto& e : envelope) {
            e = std::max(e, top - kEnvelopeFloorDb);
        }
        int rising = 0;
        int falling = 0;
        for (std::size_t j = 1; j < envelope.size(); ++j) {
            const double d = envelope[j] - envelope[j - 1];
            rising += d > kSlopeDb ? 1 : 0;
            falling += d < -kSlopeDb ? 1 : 0;
        }
        const double rise_fall = falling > 0 ? static_cast<double>(rising) / falling : 0.0;
        ++windows;
        if (share >= kMinVoiceShare && tonal >= kMinTonal && rise_fall >= kMinRiseFall &&
            syllabic_share(envelope, fps) >= kSyllableShare) {
            ++singing;
        }
    }
    out.vocal_score = windows > 0 ? static_cast<double>(singing) / windows : 0.0;

    // Waveform peaks for the player.
    out.waveform.reserve(kWaveformPoints);
    float top = *std::ranges::max_element(peak_);
    top = top > 0.0F ? top : 1.0F;
    for (int b = 0; b < kWaveformPoints; ++b) {
        const auto from = frames * static_cast<std::size_t>(b) / kWaveformPoints;
        const auto to = std::max(from + 1, frames * static_cast<std::size_t>(b + 1) / kWaveformPoints);
        float p = 0.0F;
        for (auto i = from; i < std::min(to, frames); ++i) {
            p = std::max(p, peak_[i]);
        }
        out.waveform.push_back(std::round(static_cast<double>(p / top) * 1000.0) / 1000.0);
    }
    return out;
}

std::pair<double, double> estimate_tempo(std::span<const double> onset, double rate) {
    const auto n = onset.size();
    const auto min_lag = static_cast<std::size_t>(std::floor(60.0 * rate / kMaxBpm));
    const auto max_lag = static_cast<std::size_t>(std::ceil(60.0 * rate / kMinBpm));
    if (n < max_lag * 4 || min_lag < 1) {
        return {0.0, 0.0};
    }
    // Remove the slow trend so only the pulses remain.
    std::vector<double> x(n);
    const auto half = static_cast<std::size_t>(rate / 4);
    std::vector<double> prefix(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        prefix[i + 1] = prefix[i] + onset[i];
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto lo = i > half ? i - half : 0;
        const auto hi = std::min(n, i + half + 1);
        x[i] = std::max(0.0, onset[i] - (prefix[hi] - prefix[lo]) / static_cast<double>(hi - lo));
    }
    const double mean = std::accumulate(x.begin(), x.end(), 0.0) / static_cast<double>(n);
    for (auto& v : x) {
        v -= mean;
    }
    const auto ac = [&](std::size_t lag) {
        double s = 0.0;
        for (std::size_t i = lag; i < n; ++i) {
            s += x[i] * x[i - lag];
        }
        return s / static_cast<double>(n - lag);
    };
    const double zero = ac(0);
    if (zero <= 0.0) {
        return {0.0, 0.0};
    }
    std::vector<double> r(max_lag + 2, 0.0);
    for (std::size_t lag = min_lag > 1 ? min_lag - 1 : 1; lag <= max_lag + 1; ++lag) {
        r[lag] = ac(lag);
    }
    std::size_t best = 0;
    double best_score = -1.0;
    for (std::size_t lag = min_lag; lag <= max_lag; ++lag) {
        const double bpm = 60.0 * rate / static_cast<double>(lag);
        const double octaves = std::log2(bpm / kPreferredBpm) / kTempoOctaveWidth;
        const double score = r[lag] * std::exp(-0.5 * octaves * octaves);
        if (score > best_score) {
            best_score = score;
            best = lag;
        }
    }
    // Parabolic interpolation between neighbouring lags.
    auto lag = static_cast<double>(best);
    const double a = r[best - 1];
    const double b = r[best];
    const double c = r[best + 1];
    if (const double d = a - 2.0 * b + c; d < 0.0) {
        lag += std::clamp(0.5 * (a - c) / d, -0.5, 0.5);
    }
    return {60.0 * rate / lag, clamp01(b / zero)};
}

}  // namespace tc
