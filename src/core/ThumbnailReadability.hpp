#pragma once

#include <optional>

#include <opencv2/core.hpp>

#include "core/Models.hpp"

namespace tc {

struct Readability {
    double contrast{1.0};     // WCAG contrast ratio between the text and the pixels around it (1..21)
    double text_height{0.0};  // px per text line at the small size
};

// How readable the text in `box` stays when the thumbnail is shown `small_width` px wide (the
// size of a video in the list on a phone): the box is split into its two brightness classes
// (Otsu) and the contrast ratio of their mean luminance is measured. `lines` estimates the
// number of text lines in the box.
Readability measure_readability(const cv::Mat& thumbnail_bgr, const models::Box& box, int small_width, int lines);

// The bounding box of what the text layer changed: compares the composed thumbnail with the
// same frame before the text was added. Rows from `ignore_from_y` down are ignored (the accent
// bar of one layout).
std::optional<models::Box> changed_box(const cv::Mat& base_bgr, const cv::Mat& composed_bgr,
                                       std::optional<int> ignore_from_y = std::nullopt);

}  // namespace tc
