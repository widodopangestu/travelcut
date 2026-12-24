#include "services/Magick.hpp"

namespace tc {

std::string default_text_font() {
#ifdef _WIN32
    return "Arial-Bold";
#else
    return "DejaVu-Sans-Bold";
#endif
}

std::string magick_text(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) {  // NOLINT(readability-magic-numbers)
            out += ' ';
        } else if (c == '%') {
            out += "%%";
        } else if (c == '\\') {
            out += "\\\\";
        } else {
            out += c;
        }
    }
    if (!out.empty() && out.front() == '@') {
        out.insert(out.begin(), '\\');
    }
    return out;
}

std::vector<std::string> location_text_args(const ToolsConfig& tools, std::string_view text,
                                            const TextImageStyle& style, const std::filesystem::path& output) {
    std::vector<std::string> args = {tools.magick, "-background", "none", "-fill", style.color};
    if (!style.font.empty()) {
        args.insert(args.end(), {"-font", style.font});
    }
    const int shadow = std::max(2, style.point_size / 18);  // NOLINT(readability-magic-numbers)
    args.insert(args.end(), {"-pointsize",
                             std::to_string(style.point_size),
                             "-size",
                             std::to_string(style.max_width) + "x",
                             "-gravity",
                             "West",
                             "caption:" + magick_text(text),
                             "-trim",
                             "+repage",
                             "(",
                             "+clone",
                             "-background",
                             "black",
                             "-shadow",
                             "75x" + std::to_string(shadow) + "+0+" + std::to_string(shadow / 2),
                             ")",
                             "+swap",
                             "-background",
                             "none",
                             "-layers",
                             "merge",
                             "+repage",
                             "PNG32:" + output.string()});
    return args;
}

std::string layout_name(ThumbnailLayout layout) {
    switch (layout) {
    case ThumbnailLayout::BottomLeft:
        return "kiri_bawah";
    case ThumbnailLayout::TopLeft:
        return "kiri_atas";
    case ThumbnailLayout::RightBox:
        return "kanan_kotak";
    }
    return "";
}

namespace {

std::vector<std::string> thumbnail_frame_args(const ToolsConfig& tools, const std::filesystem::path& frame) {
    const std::string size = std::to_string(kThumbWidth) + "x" + std::to_string(kThumbHeight);
    return {
        tools.magick, frame.string(),        "-resize", size + "^", "-gravity", "center", "-extent", size, "-modulate",
        "100,115",    "-sigmoidal-contrast", "3x50%"};
}

}  // namespace

std::vector<std::string> thumbnail_base_args(const ToolsConfig& tools, const std::filesystem::path& frame,
                                             const std::filesystem::path& output) {
    auto args = thumbnail_frame_args(tools, frame);
    args.insert(args.end(), {"-quality", "95", "JPEG:" + output.string()});
    return args;
}

std::vector<std::string> thumbnail_args(const ToolsConfig& tools, const std::filesystem::path& frame,
                                        std::string_view text, ThumbnailLayout layout, const ThumbnailStyle& style,
                                        const std::filesystem::path& output) {
    constexpr int kMargin = 56;
    constexpr int kPointSize = 118;
    std::vector<std::string> args = thumbnail_frame_args(tools, frame);
    std::string fill = style.text_color;
    std::string gravity = "SouthWest";
    int text_width = kThumbWidth * 3 / 4;  // NOLINT(readability-magic-numbers)
    if (layout == ThumbnailLayout::TopLeft) {
        fill = style.accent_color;
        gravity = "NorthWest";
    } else if (layout == ThumbnailLayout::RightBox) {
        gravity = "East";
        text_width = kThumbWidth / 2;
    }
    // The text block, made on its own transparent canvas.
    args.insert(args.end(), {"(", "-size", std::to_string(text_width) + "x", "-background", "none", "-fill", fill});
    if (!style.font.empty()) {
        args.insert(args.end(), {"-font", style.font});
    }
    args.insert(args.end(), {"-pointsize", std::to_string(kPointSize), "-stroke", "black", "-strokewidth", "5",
                             "-gravity", layout == ThumbnailLayout::RightBox ? "Center" : "West", "-interline-spacing",
                             "-12", "caption:" + magick_text(text), "-trim", "+repage"});
    if (layout == ThumbnailLayout::RightBox) {
        args.insert(args.end(), {"-bordercolor", style.primary_color, "-border", "28", "-background",
                                 style.primary_color, "-flatten"});
    }
    args.insert(args.end(), {"(", "+clone", "-background", "black", "-shadow", "80x10+0+8", ")", "+swap", "-background",
                             "none", "-layers", "merge", "+repage", ")", "-gravity", gravity, "-geometry",
                             "+" + std::to_string(kMargin) + "+" + std::to_string(kMargin), "-composite"});
    if (layout == ThumbnailLayout::BottomLeft) {
        // Accent bar along the bottom edge.
        args.insert(args.end(), {"-gravity", "South", "(", "-size", std::to_string(kThumbWidth) + "x18",
                                 "xc:" + style.accent_color, ")", "-composite"});
    }
    args.insert(args.end(), {"-strip", "-quality", "90", "JPEG:" + output.string()});
    return args;
}

}  // namespace tc
