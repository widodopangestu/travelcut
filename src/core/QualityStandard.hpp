#pragma once

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>

#include "core/Embedded.hpp"
#include "core/Error.hpp"
#include "core/FootageQuality.hpp"
#include "core/JsonHelpers.hpp"

namespace tc {

// The video standards of data/quality.yaml (DESIGN: Standar kualitas video).
struct HookStandard {
    double max_s{15.0};
    double logo_max_s{3.0};
};
TC_DEFINE_JSON(HookStandard, max_s, logo_max_s)

struct RhythmStandard {
    double broll_max_s{8.0};
    double static_max_s{20.0};
};
TC_DEFINE_JSON(RhythmStandard, broll_max_s, static_max_s)

struct AudioStandard {
    double target_lufs{-14.0};
    double lufs_tolerance{1.0};
    double lufs_red_tolerance{2.0};
    double true_peak_max_db{-1.0};
    double true_peak_red_db{0.0};
    double silence_db{-50.0};
    double silence_max_s{2.0};
    double silence_red_s{5.0};
};
TC_DEFINE_JSON(AudioStandard, target_lufs, lufs_tolerance, lufs_red_tolerance, true_peak_max_db, true_peak_red_db,
               silence_db, silence_max_s, silence_red_s)

struct ImageStandard {
    double black_pixel_threshold{0.10};
    double black_min_s{0.5};
    double black_red_s{1.5};
    double freeze_noise_db{-60.0};
    double freeze_max_s{3.0};
    double freeze_red_s{6.0};
};
TC_DEFINE_JSON(ImageStandard, black_pixel_threshold, black_min_s, black_red_s, freeze_noise_db, freeze_max_s,
               freeze_red_s)

struct TextStandard {
    int max_lines{2};
    double min_duration_s{2.0};
};
TC_DEFINE_JSON(TextStandard, max_lines, min_duration_s)

struct SubtitleStandard {
    int max_chars_per_line{42};
    int max_lines{2};
    int place_max_typos{2};
};
TC_DEFINE_JSON(SubtitleStandard, max_chars_per_line, max_lines, place_max_typos)

struct ThumbnailStandard {
    int width{1280};
    int height{720};
    int max_words{4};
    std::uint64_t max_bytes{2097152};
    int small_width{168};
    double min_contrast{3.0};
    double min_contrast_red{1.8};
    double min_text_height_px{6.0};
};
TC_DEFINE_JSON(ThumbnailStandard, width, height, max_words, max_bytes, small_width, min_contrast, min_contrast_red,
               min_text_height_px)

struct TitleStandard {
    int max_chars{70};
    int max_chars_red{100};
    int keyword_max_position{30};
};
TC_DEFINE_JSON(TitleStandard, max_chars, max_chars_red, keyword_max_position)

struct ChapterStandard {
    int min_count{3};
    double min_length_s{10.0};
};
TC_DEFINE_JSON(ChapterStandard, min_count, min_length_s)

// Footage checks of the analyze stage (Fase 3), moved here in Fase 6B.
TC_DEFINE_JSON(QualityThresholds, shake_minor, shake_major, blur_minor, blur_major, dark_mean, dark_fraction,
               dark_mean_major, bright_mean, bright_fraction, bright_fraction_major, too_short_s, wind_minor,
               wind_major, noise_minor, clipping_minor, clipping_major)

struct QualityStandard {
    QualityThresholds footage;
    HookStandard hook;
    RhythmStandard rhythm;
    AudioStandard audio;
    ImageStandard image;
    TextStandard text;
    SubtitleStandard subtitles;
    ThumbnailStandard thumbnail;
    TitleStandard title;
    ChapterStandard chapters;
};
TC_DEFINE_JSON(QualityStandard, footage, hook, rhythm, audio, image, text, subtitles, thumbnail, title, chapters)

// Fractions of the frame where on-screen text is not covered by YouTube's buttons and titles.
struct SafeZone {
    double left{0.05};
    double top{0.05};
    double right{0.95};
    double bottom{0.95};
};
TC_DEFINE_JSON(SafeZone, left, top, right, bottom)

constexpr int kQualityVersion = 1;
constexpr int kSafeZonesVersion = 1;

// data/quality.yaml (defaults merged with the user's file), with the `formats.<format>` overrides
// applied on top.
Result<QualityStandard> load_quality_standard(const std::filesystem::path& user_file, std::string_view format,
                                              std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// data/safe_zones.yaml; aspect such as "16:9" or "9:16".
Result<std::map<std::string, SafeZone>> load_safe_zones(
    const std::filesystem::path& user_file, std::span<const EmbeddedFile> defaults = embedded::defaults_files());

}  // namespace tc
