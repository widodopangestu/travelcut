#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/Config.hpp"
#include "core/CropPath.hpp"
#include "core/Models.hpp"

namespace tc {

enum class VideoEncoder { X264, Nvenc };

constexpr double kTargetLufs = -14.0;
constexpr double kTargetTruePeak = -1.5;  // a little under -1 dBTP so AAC encoding stays below it
constexpr double kTargetLra = 11.0;
constexpr int kAudioRate = 48000;

struct RenderSettings {
    int width{1920};
    int height{1080};
    int fps{30};
    bool preview{false};
    VideoEncoder encoder{VideoEncoder::X264};
    std::string color_filter;  // ffmpeg filters for the theme's colour preset, or empty
};

// Full HD 30 fps (preview 640x360) in the orientation of the format's aspect ("16:9", "9:16").
RenderSettings render_settings(std::string_view aspect, bool preview, VideoEncoder encoder, models::Theme theme);

// Colour preset per theme: pantai_cerah (warm, more saturated) and gunung_sejuk (cool, more
// contrast). Other themes: none.
std::string color_preset_name(models::Theme theme);
std::string color_preset_filter(models::Theme theme);

[[nodiscard]] std::string encoder_name(VideoEncoder encoder);

// A tiny NVENC encode; exit code 0 means NVENC really works on this machine.
std::vector<std::string> nvenc_probe_args(const ToolsConfig& tools);

struct SegmentSource {
    std::filesystem::path file;
    double start_s{0.0};
    double duration_s{0.0};
    int width{0};  // displayed size
    int height{0};
    bool has_audio{false};
    // A clip wider than the video (landscape clip in a 9:16 Short) is cropped along this path
    // instead of shrunk onto a blurred background. One key = a still crop.
    std::optional<std::vector<CropKey>> crop;
    // Camera colour correction towards the reference camera ("lutrgb=..."), before the theme preset.
    std::string color_fix;
    // Narration segment: the recorded voice (.wav) over the clip's own sound, which is turned down.
    std::optional<std::filesystem::path> voice;
};

enum class OverlayPlace { LowerLeft, Center };

struct TextOverlay {
    std::filesystem::path png;
    double from_s{0.0};
    double to_s{0.0};
    OverlayPlace place{OverlayPlace::LowerLeft};
};

// Where the location text goes: left, inside the safe area near the bottom (higher in vertical
// video, where YouTube Shorts shows its title).
int overlay_margin_x(const RenderSettings& settings);
int overlay_bottom_y(const RenderSettings& settings);

// The -filter_complex graph of one segment: fit into the frame (other aspect ratios, e.g.
// vertical phone clips, get a blurred copy of themselves behind them; wide clips in a vertical
// video may be cropped along source.crop), camera colour correction, colour preset, optional
// overlay (location text at the lower left, a card in the middle) with fades, and audio (silence
// for clips without sound; under a voiceover the clip's sound turned down and the voice on top)
// with tiny edge fades.
std::string segment_filter(const RenderSettings& settings, const SegmentSource& source,
                           const std::optional<TextOverlay>& overlay);

// Width of a source scaled to the video height (even, as libx264 needs).
int scaled_width(const RenderSettings& settings, const SegmentSource& source);

// Frames for the person detector: `fps` frames a second of the segment, 320 px wide JPEGs.
std::vector<std::string> crop_frames_args(const ToolsConfig& tools, const SegmentSource& source, double fps,
                                          const std::filesystem::path& pattern);

// One segment into an intermediate .mkv (H.264 + PCM), metadata dropped.
std::vector<std::string> segment_args(const ToolsConfig& tools, const RenderSettings& settings,
                                      const SegmentSource& source, const std::optional<TextOverlay>& overlay,
                                      const std::filesystem::path& output);

// "file 'name'" lines for the concat demuxer (names relative to the list file).
std::string concat_list(const std::vector<std::string>& file_names);

// Joins the segments of one section without re-encoding.
std::vector<std::string> concat_args(const ToolsConfig& tools, const std::filesystem::path& list,
                                     const std::filesystem::path& output);

struct MusicSpan {
    std::filesystem::path file;
    double offset_s{0.0};  // position inside the song
    double at_s{0.0};      // position in the video
    double length_s{0.0};
    double volume_db{-18.0};
    double ducking_db{-10.0};
};

// Joins consecutive cues of the same song into one span, so it plays on without fading.
std::vector<MusicSpan> music_spans(const models::MusicPlan& music, const std::vector<models::RenderedSection>& sections,
                                   const std::vector<std::filesystem::path>& track_files);

// Compressor ratio that lowers music under normal speech by about `ducking_db`.
double ducking_ratio(double ducking_db);

// The channel logo for a moment after the hook: logo.png in the top right corner, or the
// animated intro.* over the whole picture.
struct BrandLogo {
    std::filesystem::path file;
    bool animated{false};
    double at_s{0.0};
    double length_s{0.0};
};

constexpr double kLogoSeconds = 2.5;
constexpr double kLogoWidthShare = 0.14;  // logo.png width as a share of the video width
constexpr double kLogoMarginShare = 0.04;

// Where logo.png lands: top right, inside the margin.
int logo_width(const RenderSettings& settings);
int logo_margin(const RenderSettings& settings);

struct FinalInputs {
    std::vector<std::filesystem::path> sections;  // section .mkv files in order
    std::vector<double> section_lengths;
    double transition_s{0.0};
    std::vector<MusicSpan> music;
    std::optional<std::string> subtitles_file;  // relative to the working directory, burned in
    int subtitle_font_size{0};
    double end_screen_s{0.0};  // the last seconds get a calm background for YouTube's end screen
    std::optional<std::filesystem::path> end_screen_image;  // brand/end_screen.png, else blurred footage
    std::optional<std::filesystem::path> end_screen_video;  // brand/outro.*: wins over the image
    std::optional<BrandLogo> logo;                          // brand logo after the hook
};

// Length of the whole video after cross-fades.
double final_length(const FinalInputs& in);

std::string final_filter(const FinalInputs& in, const RenderSettings& settings);

// Video in its final encoding plus the mixed audio as PCM, in one .mkv (loudness comes next).
std::vector<std::string> final_args(const ToolsConfig& tools, const FinalInputs& in, const RenderSettings& settings,
                                    const std::filesystem::path& output);

// Pass 1 of loudnorm: measure only.
std::vector<std::string> loudnorm_measure_args(const ToolsConfig& tools, const std::filesystem::path& input);

struct LoudnormMeasurement {
    double input_i{0.0};
    double input_tp{0.0};
    double input_lra{0.0};
    double input_thresh{0.0};
    double target_offset{0.0};
    std::optional<double> output_i;  // pass 2 only
    std::optional<double> output_tp;
    std::optional<double> output_lra;
};

// Reads the JSON block loudnorm prints at the end of ffmpeg's stderr.
Result<LoudnormMeasurement> parse_loudnorm(std::string_view ffmpeg_stderr);

// Pass 2: apply the measured values linearly, AAC audio, video copied, every metadata tag
// (GPS, camera, dates) and chapter removed, faststart for upload. `length_s` is the length of the
// timeline: the sound is padded or cut to it, because loudnorm may change the length by 0.1 s.
std::vector<std::string> loudnorm_apply_args(const ToolsConfig& tools, const std::filesystem::path& input,
                                             const LoudnormMeasurement& m, double length_s,
                                             const std::filesystem::path& output);

}  // namespace tc
