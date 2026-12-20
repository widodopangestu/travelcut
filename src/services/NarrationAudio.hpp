#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Models.hpp"
#include "services/RenderArgs.hpp"

namespace tc {

constexpr double kNarrationTruePeak = -2.0;
constexpr double kNarrationLra = 11.0;
constexpr double kNarrationClipVolumeDb = -20.0;  // the clip's own sound under a voiceover

// Mono 48 kHz with the rumble under 80 Hz cut: the start of every narration chain.
std::string narration_base_filter();

// Pass 0 (afftdn only): the noise floor, as the quietest 50 ms of the recording.
std::vector<std::string> noise_floor_args(const ToolsConfig& tools, const std::filesystem::path& raw);

constexpr double kDefaultNoiseFloorDb = -50.0;  // when the recording has no quiet moment to measure
constexpr double kMinQuietGapDb = 6.0;          // a pause must be this much under the average level

// The quietest moment ("RMS trough") when it is clearly quieter than the recording as a whole
// ("RMS level"): a pause between sentences. Without one (talking non-stop, a test tone) the
// quietest moment is speech, and using it as the noise floor would remove the voice.
std::optional<double> parse_noise_floor(std::string_view ffmpeg_log);

// The base chain, then the chosen noise reduction:
//   afftdn  FFT denoiser set to the measured noise floor (always available; its own noise
//           tracking misses steady hiss, so the floor is measured first)
//   arnndn  RNNoise model; `rnnoise_model` is the .rnnn file name, relative to the working folder
//   tanpa   none
std::string narration_clean_filter(models::NoiseFilter filter, const std::string& rnnoise_model,
                                   double noise_floor_db = kDefaultNoiseFloorDb);

// Pass 1: loudness of the cleaned recording.
std::vector<std::string> narration_measure_args(const ToolsConfig& tools, const std::filesystem::path& raw,
                                                const std::string& clean_filter, double target_lufs);

// Pass 2: cleaned, brought linearly to `target_lufs`, written as 48 kHz mono PCM .wav.
std::vector<std::string> narration_apply_args(const ToolsConfig& tools, const std::filesystem::path& raw,
                                              const std::string& clean_filter, double target_lufs,
                                              const LoudnormMeasurement& measured, const std::filesystem::path& output);

// Length of a PCM .wav file from its header (RIFF "fmt " byte rate and "data" size).
Result<double> wav_duration(const std::filesystem::path& wav);

// Loudness of the speech in a clip: `duration_s` seconds from `start_s`, audio only.
std::vector<std::string> speech_level_args(const ToolsConfig& tools, const std::filesystem::path& source,
                                           double start_s, double duration_s);

}  // namespace tc
