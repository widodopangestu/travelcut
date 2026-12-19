#pragma once

#include <optional>
#include <span>
#include <vector>

namespace tc {

// What the Bank Musik measures from the samples of a song, without AI.
struct AudioFeatures {
    double duration_s{0.0};
    std::optional<double> bpm;  // empty when the beat is not steady enough
    double bpm_confidence{0.0};
    double energy{0.0};            // mean short-term level, -40..-6 dBFS mapped to 0..1
    double energy_variation{0.0};  // spread of the 1-second level, 0..12 dB mapped to 0..1
    double vocal_score{0.0};       // share of the song that looks like singing (rough)
    double start_s{0.0};           // after leading silence
    double end_s{0.0};             // before trailing silence or a long quiet tail
    std::vector<double> waveform;  // kWaveformPoints peaks, 0..1
};

inline constexpr int kAnalysisSampleRate = 16000;  // what analysis_audio_args delivers
inline constexpr int kWaveformPoints = 120;
inline constexpr double kMinBpmConfidence = 0.2;

// Streams mono float samples in and computes the features at the end. Frames of 512 samples
// with a hop of 10 ms: level, spectral flux (onsets, for the tempo) and the voice band
// (300-3400 Hz, for the singing guess).
class AudioAnalyzer {
public:
    explicit AudioAnalyzer(int sample_rate = kAnalysisSampleRate);

    void feed(std::span<const float> samples);
    [[nodiscard]] AudioFeatures finish();

private:
    void frame(std::span<const float> samples);

    int rate_;
    int hop_;
    std::vector<float> window_;   // Hann
    std::vector<float> pending_;  // samples not yet in a frame
    std::vector<float> previous_magnitude_;
    std::size_t total_{0};
    // Per frame.
    std::vector<double> level_db_;
    std::vector<double> flux_;
    std::vector<double> voice_db_;
    std::vector<double> voice_power_;
    std::vector<double> total_power_;
    std::vector<double> tonal_;
    std::vector<float> peak_;
};

// Tempo from an onset envelope sampled at `rate` per second: autocorrelation over 60-200 BPM
// with a preference around 120 BPM. Returns {bpm, confidence 0..1}.
std::pair<double, double> estimate_tempo(std::span<const double> onset, double rate);

}  // namespace tc
