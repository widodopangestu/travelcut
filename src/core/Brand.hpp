#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Error.hpp"

namespace tc {

// The channel's brand in <DATA>/brand/:
//   logo.png             shown for a moment after the hook, and on thumbnails
//   intro.(mov|webm|mp4) animated logo, replaces logo.png after the hook (at most 3 s are used)
//   outro.(mp4|mov|webm) background behind YouTube's end screen
//   end_screen.png       still background behind the end screen (when there is no outro)
//   fonts/               font files; each needs its licence file (OFL.txt, LICENSE.txt, ...)
// Colours stay in style.yaml (colors).
struct FontFile {
    std::string name;  // relative to brand/fonts/, '/' separated: "Nunito/Nunito-Bold.ttf"
    std::filesystem::path path;
    std::optional<std::filesystem::path> license_file;
    std::string license;  // recognised licence name, empty when none
    std::string problem;  // Indonesian, empty when the font may be used

    [[nodiscard]] bool usable() const { return problem.empty(); }
};

struct BrandAssets {
    std::filesystem::path dir;
    std::optional<std::filesystem::path> logo;
    std::optional<std::filesystem::path> intro;
    std::optional<std::filesystem::path> outro;
    std::optional<std::filesystem::path> end_screen;
    std::vector<FontFile> fonts;
};

BrandAssets scan_brand(const std::filesystem::path& brand_dir);

// Name of a free font licence found in `text` ("SIL Open Font License", "Apache License 2.0",
// ...), or empty.
std::string recognize_font_license(std::string_view text);

// The licence file of a font: one of OFL.txt, LICENSE(.txt|.md), <font name>.(ofl|license).txt
// in the font's folder or a parent folder up to `fonts_root`.
std::optional<std::filesystem::path> find_font_license(const std::filesystem::path& font,
                                                       const std::filesystem::path& fonts_root);

const FontFile* find_font(const BrandAssets& brand, std::string_view name);

// A font setting of style.yaml turned into what ImageMagick gets.
struct ResolvedFont {
    std::string path;     // font file for magick; empty = the default font
    std::string name;     // the brand font used, empty = default
    std::string warning;  // Indonesian, when the configured font was refused
};

// Empty setting = default font. A brand font with a free licence = that file. Anything else
// (no licence file, unknown licence, a system font name, a missing file) is refused with a
// warning, and the default font is used.
ResolvedFont resolve_font(const BrandAssets& brand, const std::string& configured, std::string_view role);

// Refuses style fonts that resolve_font would refuse (saving settings, uploading).
Result<void> check_style_font(const BrandAssets& brand, const std::string& configured, std::string_view role);

// Validates an uploaded font file name (letters, digits, '-', '_', '.', ending in .ttf/.otf).
bool valid_font_file_name(std::string_view name);

}  // namespace tc
