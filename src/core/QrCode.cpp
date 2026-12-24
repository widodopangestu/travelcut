#include "core/QrCode.hpp"

#include <format>
#include <string>

#include <qrcodegen.hpp>

namespace tc {

namespace {
constexpr int kBorder = 4;
}  // namespace

Result<std::string> qr_svg(std::string_view text) {
    try {
        const auto qr = qrcodegen::QrCode::encodeText(std::string(text).c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int size = qr.getSize() + 2 * kBorder;
        std::string path;
        for (int y = 0; y < qr.getSize(); ++y) {
            for (int x = 0; x < qr.getSize(); ++x) {
                if (qr.getModule(x, y)) {
                    path += std::format("M{},{}h1v1h-1z", x + kBorder, y + kBorder);
                }
            }
        }
        return std::format(
            R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {0} {0}" shape-rendering="crispEdges" role="img">)"
            R"(<rect width="100%" height="100%" fill="#FFFFFF"/><path d="{1}" fill="#000000"/></svg>)",
            size, path);
    } catch (const std::exception& e) {
        return make_error(ErrorCode::InvalidArgument, "Teks terlalu panjang untuk QR code.", e.what());
    }
}

Result<std::string> qr_terminal(std::string_view text) {
    try {
        const auto qr = qrcodegen::QrCode::encodeText(std::string(text).c_str(), qrcodegen::QrCode::Ecc::LOW);
        const int n = qr.getSize();
        const auto dark = [&](int x, int y) { return x >= 0 && y >= 0 && x < n && y < n && qr.getModule(x, y); };
        std::string out;
        constexpr int kQuiet = 2;
        for (int y = -kQuiet; y < n + kQuiet; y += 2) {
            for (int x = -kQuiet; x < n + kQuiet; ++x) {
                const bool top = dark(x, y);
                const bool bottom = dark(x, y + 1);
                // Light modules are drawn, dark ones left blank: works on dark terminal themes.
                if (!top && !bottom) {
                    out += "\u2588";
                } else if (!top) {
                    out += "\u2580";
                } else if (!bottom) {
                    out += "\u2584";
                } else {
                    out += " ";
                }
            }
            out += "\n";
        }
        return out;
    } catch (const std::exception& e) {
        return make_error(ErrorCode::InvalidArgument, "Teks terlalu panjang untuk QR code.", e.what());
    }
}

}  // namespace tc
