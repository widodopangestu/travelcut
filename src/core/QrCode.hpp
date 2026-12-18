#pragma once

#include <string>
#include <string_view>

#include "core/Error.hpp"

namespace tc {

// A QR code as a standalone SVG (black modules on white, 4-module quiet zone), for showing a link
// on screen that the phone camera can open.
Result<std::string> qr_svg(std::string_view text);

// The same QR code drawn with Unicode half blocks for a terminal (two modules per character).
Result<std::string> qr_terminal(std::string_view text);

}  // namespace tc
