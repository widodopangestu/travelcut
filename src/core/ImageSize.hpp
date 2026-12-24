#pragma once

#include <filesystem>
#include <optional>
#include <utility>

namespace tc {

// Width and height from a PNG file's header. OpenCV is built without PNG support (only JPEG
// is needed for keyframes), so PNGs made by ImageMagick are measured this way.
std::optional<std::pair<int, int>> png_size(const std::filesystem::path& file);

}  // namespace tc
