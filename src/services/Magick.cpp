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

}  // namespace tc
