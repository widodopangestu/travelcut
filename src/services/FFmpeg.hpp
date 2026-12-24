#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "services/ProcessRunner.hpp"

namespace tc {

// What ingest needs from ffprobe, already normalised.
struct MediaInfo {
    double duration_s{0.0};
    int coded_width{0};
    int coded_height{0};
    int rotation{0};  // clockwise degrees needed for display: 0, 90, 180 or 270
    double fps{0.0};
    bool has_video{false};
    bool has_audio{false};
    std::string video_codec;
    std::optional<std::string> recorded_at;  // ISO 8601 UTC ("...Z") or with the camera's offset
    std::optional<std::string> make;
    std::optional<std::string> model;
    std::optional<double> latitude;
    std::optional<double> longitude;

    // Size as shown to the viewer (width and height swapped for 90/270 rotation).
    [[nodiscard]] int display_width() const { return rotation % 180 == 0 ? coded_width : coded_height; }
    [[nodiscard]] int display_height() const { return rotation % 180 == 0 ? coded_height : coded_width; }
};

// Parses `ffprobe -print_format json -show_format -show_streams` output.
Result<MediaInfo> parse_ffprobe_json(std::string_view json_text, std::string_view label);

// Parses an ISO 6709 location such as "+07.7956+110.3695+012.000/".
std::optional<std::pair<double, double>> parse_iso6709(std::string_view text);

// --- argument builders (golden-tested; never a shell string) ---

std::vector<std::string> ffprobe_args(const ToolsConfig& tools, const std::filesystem::path& input);

// 540p H.264 proxy with faststart for browser preview. ffmpeg applies the rotation
// metadata itself (autorotate), so the short side of the displayed picture becomes 540.
std::vector<std::string> proxy_args(const ToolsConfig& tools, const std::filesystem::path& input,
                                    const std::filesystem::path& output, bool has_audio);

// 16 kHz mono 32-bit float raw PCM, the input format of whisper.cpp.
std::vector<std::string> speech_audio_args(const ToolsConfig& tools, const std::filesystem::path& input,
                                           const std::filesystem::path& output);

// Gray frames for analysis: kAnalysisFps frames per second, scaled to width x height, full
// luma range, raw bytes on stdout (no -progress: stdout carries the frames).
std::vector<std::string> analysis_frames_args(const ToolsConfig& tools, const std::filesystem::path& input, int width,
                                              int height, double fps);

// Same audio as speech_audio_args, but streamed raw to stdout for the quality checks.
std::vector<std::string> analysis_audio_args(const ToolsConfig& tools, const std::filesystem::path& input);

// One frame at `time_s` as an image; the format follows the output extension (the analyze
// stage uses .bmp). Fast input seek.
std::vector<std::string> keyframe_args(const ToolsConfig& tools, const std::filesystem::path& input, double time_s,
                                       const std::filesystem::path& output);

// Follows `-progress pipe:1` output ("out_time_us=...", "progress=end").
class FFmpegProgressParser {
public:
    explicit FFmpegProgressParser(double duration_s) : duration_s_(duration_s) {}
    // Returns the new percentage (0..100) when a line moves progress forward.
    std::optional<double> feed(std::string_view line);

private:
    double duration_s_;
    double last_percent_{-1.0};
};

using PercentCallback = std::function<void(double)>;

// Runs ffprobe/ffmpeg through an IProcessRunner.
class FFmpegRunner {
public:
    FFmpegRunner(IProcessRunner& process, ToolsConfig tools) : process_(process), tools_(std::move(tools)) {}

    [[nodiscard]] const ToolsConfig& tools() const { return tools_; }

    Result<MediaInfo> probe(const std::filesystem::path& input, std::stop_token stop = {});

    // Runs ffmpeg with `args` (argv[0] included) and reports percent progress for a job
    // producing `duration_s` seconds of output.
    Result<void> run(const std::vector<std::string>& args, double duration_s, const PercentCallback& on_percent,
                     std::stop_token stop, std::string_view label);

    // Like run(), but returns ffmpeg's stderr (where loudnorm prints its measurements).
    // `working_dir`: where relative paths in the arguments are resolved (default: unchanged).
    Result<std::string> run_capture(const std::vector<std::string>& args, double duration_s,
                                    const PercentCallback& on_percent, std::stop_token stop, std::string_view label,
                                    const std::optional<std::filesystem::path>& working_dir = std::nullopt);

    // Runs ffmpeg and hands its raw stdout to `on_data` chunk by chunk (never kept in memory).
    Result<void> stream(const std::vector<std::string>& args, double duration_s,
                        const std::function<void(std::string_view)>& on_data, std::stop_token stop,
                        std::string_view label);

private:
    Result<ProcessResult> execute(const std::vector<std::string>& args, ProcessOptions options, double duration_s,
                                  std::string_view label);

    IProcessRunner& process_;
    ToolsConfig tools_;
};

}  // namespace tc
