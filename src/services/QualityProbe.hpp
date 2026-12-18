#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Config.hpp"
#include "core/QualityStandard.hpp"

namespace tc {

struct TimeSpan {
    double start_s{0.0};
    double end_s{0.0};
    [[nodiscard]] double length() const { return end_s - start_s; }
};

// What ffmpeg measured on a rendered file.
struct MediaMeasurements {
    std::optional<double> integrated_lufs;
    std::optional<double> loudness_range;
    std::optional<double> true_peak_db;
    std::vector<TimeSpan> black;
    std::vector<TimeSpan> frozen;
    std::vector<TimeSpan> silent;
};

// One decoding pass: ebur128 (loudness and true peak), blackdetect, freezedetect and
// silencedetect, with the shortest lengths at the yellow thresholds of the standard.
std::vector<std::string> quality_probe_args(const ToolsConfig& tools, const std::filesystem::path& input,
                                            const QualityStandard& standard, bool has_audio = true);

// Reads the log of quality_probe_args. Spans still open at the end of the file end at
// `duration_s`.
MediaMeasurements parse_quality_log(std::string_view log, double duration_s);

}  // namespace tc
