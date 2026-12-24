#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/Cards.hpp"
#include "core/Config.hpp"

namespace tc {

struct TextImageStyle {
    std::string color{"#FFFFFF"};
    std::string font;  // empty: ImageMagick's default font
    int point_size{54};
    int max_width{900};
};

// Bold sans font used when style.yaml names none: DejaVu Sans on Linux, Arial on
// Windows and macOS.
std::string default_text_font();

// Text for ImageMagick's caption: coder: '%' and '\' escaped, a leading '@' (which would read a
// file) neutralised, control characters dropped.
std::string magick_text(std::string_view text);

// Transparent PNG with the location text (wrapped to max_width) and a soft shadow.
std::vector<std::string> location_text_args(const ToolsConfig& tools, std::string_view text,
                                            const TextImageStyle& style, const std::filesystem::path& output);

struct CardStyle {
    std::string font;  // empty: ImageMagick's default font
    std::string text_color{"#FFFFFF"};
    std::string accent_color{"#FFC107"};
};

// Size of a card image for a video `video_height` high (Full HD reference: 1100 px wide).
struct CardSize {
    int width{0};
    int height{0};
};
CardSize card_size(const CardContent& card, int video_width, int video_height);

// Transparent PNG: a dark rounded panel with the title in the accent colour, rows with the
// value right-aligned, a line above totals, quotes and notes smaller. Laid over the video.
std::vector<std::string> card_args(const ToolsConfig& tools, const CardContent& card, const CardStyle& style,
                                   int video_width, int video_height, const std::filesystem::path& output);

constexpr int kThumbWidth = 1280;
constexpr int kThumbHeight = 720;

// Three layouts so the variants look different: big text bottom-left with an accent bar,
// accent-coloured text top-left, white text on a primary-coloured box at the right.
enum class ThumbnailLayout { BottomLeft, TopLeft, RightBox };
std::string layout_name(ThumbnailLayout layout);

struct ThumbnailStyle {
    std::string font;  // empty: ImageMagick's default font
    std::string text_color{"#FFFFFF"};
    std::string accent_color{"#FFC107"};
    std::string primary_color{"#1E88E5"};
    std::optional<std::filesystem::path> logo;  // brand/logo.png, in the corner away from the text
};

constexpr int kThumbLogoWidth = 180;

// A 1280x720 JPEG: the frame cropped to fill 16:9 and made a little more vivid, the text
// (upper case, outlined, with shadow) in the chosen layout, metadata stripped.
// The same picture without any text, for finding where the text went (quality check). JPEG,
// because OpenCV is built without PNG support.
std::vector<std::string> thumbnail_base_args(const ToolsConfig& tools, const std::filesystem::path& frame,
                                             const std::filesystem::path& output);

std::vector<std::string> thumbnail_args(const ToolsConfig& tools, const std::filesystem::path& frame,
                                        std::string_view text, ThumbnailLayout layout, const ThumbnailStyle& style,
                                        const std::filesystem::path& output);

}  // namespace tc
