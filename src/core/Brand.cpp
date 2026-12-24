#include "core/Brand.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::array kVideoExtensions = {".mov", ".webm", ".mp4", ".mkv"};
constexpr std::array kFontExtensions = {".ttf", ".otf"};
constexpr std::size_t kMaxLicenseBytes = std::size_t{256} * 1024;

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::optional<fs::path> first_with_stem(const fs::path& dir, std::string_view stem) {
    std::error_code ec;
    for (const auto* ext : kVideoExtensions) {
        auto file = dir / (std::string(stem) + ext);
        if (fs::is_regular_file(file, ec)) {
            return file;
        }
    }
    return std::nullopt;
}

std::optional<fs::path> if_file(const fs::path& file) {
    std::error_code ec;
    if (fs::is_regular_file(file, ec)) {
        return file;
    }
    return std::nullopt;
}

std::string read_prefix(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::string text(kMaxLicenseBytes, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(in.gcount()));
    return text;
}

bool is_font(const fs::path& p) {
    const auto ext = lower(p.extension().string());
    return std::ranges::find(kFontExtensions, ext) != kFontExtensions.end();
}

}  // namespace

std::string recognize_font_license(std::string_view text) {
    const auto t = lower(text);
    struct Known {
        const char* needle;
        const char* name;
    };
    static constexpr std::array kKnown = {
        Known{"sil open font license", "SIL Open Font License"},
        Known{"apache license", "Apache License 2.0"},
        Known{"ubuntu font licence", "Ubuntu Font Licence"},
        Known{"bitstream vera", "Bitstream Vera License"},
        Known{"creative commons zero", "CC0"},
        Known{"cc0 1.0", "CC0"},
        Known{"permission is hereby granted, free of charge", "MIT License"},
    };
    for (const auto& k : kKnown) {
        if (t.find(k.needle) != std::string::npos) {
            return k.name;
        }
    }
    return "";
}

std::optional<fs::path> find_font_license(const fs::path& font, const fs::path& fonts_root) {
    const std::string stem = lower(font.stem().string());
    const std::array own = {stem + ".ofl.txt", stem + ".license.txt", stem + ".license"};
    static constexpr std::array kShared = {"ofl.txt", "ofl-1.1.txt", "license.txt",
                                           "license", "license.md",  "licence.txt"};
    std::error_code ec;
    const auto root = fs::weakly_canonical(fonts_root, ec);
    for (fs::path dir = font.parent_path();; dir = dir.parent_path()) {
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            const auto name = lower(entry.path().filename().string());
            const bool mine = std::ranges::find(own, name) != own.end();
            const bool shared = std::ranges::find(kShared, name) != kShared.end();
            if (mine || shared) {
                return entry.path();
            }
        }
        if (fs::weakly_canonical(dir, ec) == root || dir == dir.parent_path() || dir.empty()) {
            break;
        }
    }
    return std::nullopt;
}

BrandAssets scan_brand(const fs::path& brand_dir) {
    BrandAssets b;
    b.dir = brand_dir;
    b.logo = if_file(brand_dir / "logo.png");
    b.intro = first_with_stem(brand_dir, "intro");
    b.outro = first_with_stem(brand_dir, "outro");
    b.end_screen = if_file(brand_dir / "end_screen.png");
    const auto fonts_dir = brand_dir / "fonts";
    std::error_code ec;
    if (!fs::is_directory(fonts_dir, ec)) {
        return b;
    }
    for (auto it = fs::recursive_directory_iterator(fonts_dir, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec) || !is_font(it->path())) {
            continue;
        }
        FontFile f;
        f.path = it->path();
        f.name = fs::relative(it->path(), fonts_dir, ec).generic_string();
        f.license_file = find_font_license(it->path(), fonts_dir);
        if (!f.license_file) {
            f.problem = "Font " + f.name +
                        " tidak punya file lisensi. Simpan OFL.txt (atau LICENSE.txt) dari situs font itu di "
                        "folder yang sama.";
        } else {
            f.license = recognize_font_license(read_prefix(*f.license_file));
            if (f.license.empty()) {
                f.problem = "Lisensi font " + f.name + " (" + f.license_file->filename().string() +
                            ") tidak dikenali sebagai lisensi bebas seperti SIL Open Font License. Pilih font OFL.";
            }
        }
        b.fonts.push_back(std::move(f));
    }
    std::ranges::sort(b.fonts, {}, &FontFile::name);
    return b;
}

const FontFile* find_font(const BrandAssets& brand, std::string_view name) {
    if (name.empty()) {
        return nullptr;
    }
    for (const auto& f : brand.fonts) {
        if (f.name == name) {
            return &f;
        }
    }
    const FontFile* by_file = nullptr;
    for (const auto& f : brand.fonts) {
        if (f.path.filename() == name) {
            if (by_file != nullptr) {
                return nullptr;  // ambiguous: the full name is needed
            }
            by_file = &f;
        }
    }
    return by_file;
}

ResolvedFont resolve_font(const BrandAssets& brand, const std::string& configured, std::string_view role) {
    ResolvedFont out;
    if (configured.empty()) {
        return out;
    }
    const auto* font = find_font(brand, configured);
    if (font == nullptr) {
        out.warning = "Font " + std::string(role) + " \"" + configured +
                      "\" tidak ada di folder brand/fonts; dipakai font bawaan. Simpan file font beserta "
                      "lisensinya di brand/fonts.";
        return out;
    }
    if (!font->usable()) {
        out.warning = font->problem + " Dipakai font bawaan.";
        return out;
    }
    out.path = font->path.string();
    out.name = font->name;
    return out;
}

Result<void> check_style_font(const BrandAssets& brand, const std::string& configured, std::string_view role) {
    const auto resolved = resolve_font(brand, configured, role);
    if (!resolved.warning.empty()) {
        const auto* font = find_font(brand, configured);
        return make_error(ErrorCode::Validation,
                          font != nullptr ? font->problem
                                          : "Font " + std::string(role) + " \"" + configured +
                                                "\" tidak ada di brand/fonts. Unggah file font beserta lisensinya "
                                                "di halaman Brand.");
    }
    return {};
}

bool valid_font_file_name(std::string_view name) {
    if (name.empty() || name.size() > 120 || name.front() == '.') {  // NOLINT(readability-magic-numbers)
        return false;
    }
    const bool chars = std::ranges::all_of(
        name, [](unsigned char c) { return std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == ' '; });
    return chars && is_font(fs::path(std::string(name)));
}

}  // namespace tc
