#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/Config.hpp"

namespace tc {

struct TextImageStyle {
    std::string color{"#FFFFFF"};
    std::string font;  // empty: ImageMagick's default font
    int point_size{54};
    int max_width{900};
};

// Bold sans font used when style.yaml names none: DejaVu Sans on Linux, Arial on Windows.
std::string default_text_font();

// Text for ImageMagick's caption: coder: '%' and '\' escaped, a leading '@' (which would read a
// file) neutralised, control characters dropped.
std::string magick_text(std::string_view text);

// Transparent PNG with the location text (wrapped to max_width) and a soft shadow.
std::vector<std::string> location_text_args(const ToolsConfig& tools, std::string_view text,
                                            const TextImageStyle& style, const std::filesystem::path& output);

}  // namespace tc
