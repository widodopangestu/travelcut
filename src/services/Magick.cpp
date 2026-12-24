#include "services/Magick.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace tc {

std::string default_text_font() {
#ifdef _WIN32
    return "Arial-Bold";
#elif defined(__APPLE__)
    // Homebrew's ImageMagick knows no font names, only files.
    return "/System/Library/Fonts/Supplemental/Arial Bold.ttf";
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

namespace {

// Card layout in Full HD pixels, scaled to the video.
constexpr double kCardWidth = 1100.0;
constexpr double kCardPad = 56.0;
constexpr double kCardTitle = 64.0;
constexpr double kCardTitleLine = 96.0;
constexpr double kCardText = 40.0;
constexpr double kCardSmall = 34.0;
constexpr double kCardLine = 58.0;
constexpr double kCardRadius = 32.0;
constexpr double kCardMaxWidthShare = 0.9;
constexpr double kReference = 1080.0;

double card_scale(int video_width, int video_height) {
    const double by_height = (video_width > video_height ? video_height : video_width) / kReference;
    return by_height;
}

}  // namespace

CardSize card_size(const CardContent& card, int video_width, int video_height) {
    const double k = card_scale(video_width, video_height);
    const int width = static_cast<int>(std::lround(std::min(kCardWidth * k, video_width * kCardMaxWidthShare)));
    const double height = kCardPad * 2 + kCardTitleLine + static_cast<double>(card.lines.size()) * kCardLine;
    return {width, static_cast<int>(std::lround(height * k))};
}

std::vector<std::string> card_args(const ToolsConfig& tools, const CardContent& card, const CardStyle& style,
                                   int video_width, int video_height, const std::filesystem::path& output) {
    const double k = card_scale(video_width, video_height);
    const auto [w, h] = card_size(card, video_width, video_height);
    const auto px = [&](double v) { return std::to_string(static_cast<int>(std::lround(v * k))); };
    const int pad = static_cast<int>(std::lround(kCardPad * k));
    std::vector<std::string> args = {tools.magick,
                                     "-size",
                                     std::to_string(w) + "x" + std::to_string(h),
                                     "xc:none",
                                     "-fill",
                                     "#000000C0",
                                     "-draw",
                                     "roundrectangle 0,0," + std::to_string(w - 1) + "," + std::to_string(h - 1) + "," +
                                         px(kCardRadius) + "," + px(kCardRadius)};
    if (!style.font.empty()) {
        args.insert(args.end(), {"-font", style.font});
    }
    const auto at = [&](double y_ref) { return "+" + std::to_string(pad) + "+" + px(y_ref); };
    args.insert(args.end(), {"-fill", style.accent_color, "-pointsize", px(kCardTitle), "-gravity", "NorthWest",
                             "-annotate", at(kCardPad), magick_text(card.title)});
    double y = kCardPad + kCardTitleLine;
    for (const auto& line : card.lines) {
        const bool small = line.kind == CardLine::Kind::Quote || line.kind == CardLine::Kind::Note;
        std::string color = small ? std::string("#DDDDDD") : style.text_color;
        if (line.kind == CardLine::Kind::Total) {
            color = style.accent_color;
        }
        if (line.kind == CardLine::Kind::Total) {
            const std::string ly = px(y - kCardLine * 0.18);  // NOLINT(readability-magic-numbers)
            args.insert(args.end(), {"-stroke", "#FFFFFF66", "-strokewidth", px(2), "-draw",
                                     std::format("line {},{} {},{}", pad, ly, w - pad, ly), "-stroke", "none"});
        }
        args.insert(args.end(), {"-fill", color, "-pointsize", px(small ? kCardSmall : kCardText), "-gravity",
                                 "NorthWest", "-annotate", at(y), magick_text(line.left)});
        if (!line.right.empty()) {
            args.insert(args.end(), {"-gravity", "NorthEast", "-annotate", at(y), magick_text(line.right)});
        }
        y += kCardLine;
    }
    args.push_back("PNG32:" + output.string());
    return args;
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
    if (style.logo) {
        // The channel logo in a corner the text does not use.
        std::string corner = "NorthEast";
        if (layout == ThumbnailLayout::TopLeft) {
            corner = "SouthEast";
        } else if (layout == ThumbnailLayout::RightBox) {
            corner = "NorthWest";
        }
        const int bottom_gap = layout == ThumbnailLayout::TopLeft ? kMargin / 2 : 0;
        args.insert(args.end(),
                    {"(", style.logo->string(), "-resize", std::to_string(kThumbLogoWidth) + "x", ")", "-gravity",
                     corner, "-geometry",
                     "+" + std::to_string(kMargin / 2) + "+" + std::to_string(kMargin / 2 + bottom_gap), "-composite"});
    }
    args.insert(args.end(), {"-strip", "-quality", "90", "JPEG:" + output.string()});
    return args;
}

}  // namespace tc
