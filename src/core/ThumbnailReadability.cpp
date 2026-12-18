#include "core/ThumbnailReadability.hpp"

#include <algorithm>
#include <cmath>

#include <opencv2/imgproc.hpp>

namespace tc {

namespace {

constexpr int kChangeThreshold = 48;  // grey levels; JPEG noise stays below

// Relative luminance of an sRGB grey value 0..255.
double luminance(double grey) {
    const double c = grey / 255.0;                                         // NOLINT
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);  // NOLINT
}

}  // namespace

Readability measure_readability(const cv::Mat& thumbnail_bgr, const models::Box& box, int small_width, int lines) {
    Readability out;
    if (thumbnail_bgr.empty() || box.width <= 0 || box.height <= 0 || small_width <= 0) {
        return out;
    }
    const double scale = static_cast<double>(small_width) / thumbnail_bgr.cols;
    cv::Mat small;
    cv::resize(thumbnail_bgr, small, cv::Size(), scale, scale, cv::INTER_AREA);
    cv::Rect rect(static_cast<int>(std::floor(box.x * scale)), static_cast<int>(std::floor(box.y * scale)),
                  std::max(1, static_cast<int>(std::ceil(box.width * scale))),
                  std::max(1, static_cast<int>(std::ceil(box.height * scale))));
    rect &= cv::Rect(0, 0, small.cols, small.rows);
    out.text_height = box.height * scale / std::max(1, lines);
    if (rect.area() < 4) {  // NOLINT(readability-magic-numbers)
        return out;
    }
    cv::Mat grey;
    cv::cvtColor(small(rect), grey, cv::COLOR_BGR2GRAY);
    cv::Mat mask;
    cv::threshold(grey, mask, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);  // NOLINT(readability-magic-numbers)
    cv::Mat inverse;
    cv::bitwise_not(mask, inverse);
    if (cv::countNonZero(mask) == 0 || cv::countNonZero(inverse) == 0) {
        return out;
    }
    const double bright = luminance(cv::mean(grey, mask)[0]);
    const double dark = luminance(cv::mean(grey, inverse)[0]);
    out.contrast = (std::max(bright, dark) + 0.05) / (std::min(bright, dark) + 0.05);  // NOLINT
    return out;
}

std::optional<models::Box> changed_box(const cv::Mat& base_bgr, const cv::Mat& composed_bgr,
                                       std::optional<int> ignore_from_y) {
    if (base_bgr.empty() || composed_bgr.empty() || base_bgr.size() != composed_bgr.size()) {
        return std::nullopt;
    }
    cv::Mat a;
    cv::Mat b;
    cv::cvtColor(base_bgr, a, cv::COLOR_BGR2GRAY);
    cv::cvtColor(composed_bgr, b, cv::COLOR_BGR2GRAY);
    cv::Mat diff;
    cv::absdiff(a, b, diff);
    cv::threshold(diff, diff, kChangeThreshold, 255, cv::THRESH_BINARY);  // NOLINT(readability-magic-numbers)
    if (ignore_from_y && *ignore_from_y < diff.rows) {
        diff.rowRange(std::max(0, *ignore_from_y), diff.rows).setTo(0);
    }
    // Drop isolated specks (JPEG ringing) before taking the bounds.
    cv::morphologyEx(diff, diff, cv::MORPH_OPEN, cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3)));
    std::vector<cv::Point> points;
    cv::findNonZero(diff, points);
    if (points.empty()) {
        return std::nullopt;
    }
    const auto r = cv::boundingRect(points);
    return models::Box{r.x, r.y, r.width, r.height};
}

}  // namespace tc
