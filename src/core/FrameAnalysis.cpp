#include "core/FrameAnalysis.hpp"

#include <algorithm>
#include <cmath>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

namespace tc {

namespace {

constexpr int kHistBins = 32;
constexpr double kHistWeight = 0.6;
constexpr double kDiffWeight = 0.4;
constexpr double kDiffScale = 4.0;  // mean abs difference of 64/255 counts as fully different
constexpr double kMinShiftResponse = 0.1;

cv::Mat wrap(std::span<const std::uint8_t> gray, int width, int height) {
    // OpenCV wants a mutable pointer but only reads from it here.
    return {height, width, CV_8UC1, const_cast<std::uint8_t*>(gray.data())};  // NOLINT
}

cv::Mat histogram(const cv::Mat& gray) {
    cv::Mat hist;
    const int channels[] = {0};                                           // NOLINT
    const int sizes[] = {kHistBins};                                      // NOLINT
    const float range[] = {0.0F, 256.0F};                                 // NOLINT
    const float* ranges[] = {range};                                      // NOLINT
    cv::calcHist(&gray, 1, channels, cv::Mat(), hist, 1, sizes, ranges);  // NOLINT
    cv::normalize(hist, hist, 1.0, 0.0, cv::NORM_L1);
    return hist;
}

}  // namespace

struct FrameAnalyzer::Impl {
    int width{0};
    int height{0};
    double fps{0.0};
    cv::Mat window;  // Hanning window for phase correlation
    cv::Mat previous_float;
    cv::Mat previous_gray;
    cv::Mat previous_hist;
    std::vector<char> pending;
    std::vector<FrameStats> frames;
};

FrameAnalyzer::FrameAnalyzer(int width, int height, double fps) : impl_(std::make_unique<Impl>()) {
    impl_->width = width;
    impl_->height = height;
    impl_->fps = fps;
    cv::createHanningWindow(impl_->window, cv::Size(width, height), CV_64F);
}

FrameAnalyzer::~FrameAnalyzer() = default;
FrameAnalyzer::FrameAnalyzer(FrameAnalyzer&&) noexcept = default;
FrameAnalyzer& FrameAnalyzer::operator=(FrameAnalyzer&&) noexcept = default;

int FrameAnalyzer::width() const {
    return impl_->width;
}
int FrameAnalyzer::height() const {
    return impl_->height;
}
std::size_t FrameAnalyzer::frame_bytes() const {
    return static_cast<std::size_t>(impl_->width) * static_cast<std::size_t>(impl_->height);
}
const std::vector<FrameStats>& FrameAnalyzer::frames() const {
    return impl_->frames;
}

FrameStats FrameAnalyzer::add(std::span<const std::uint8_t> gray) {
    auto& s = *impl_;
    const cv::Mat frame = wrap(gray, s.width, s.height);
    FrameStats stats;
    stats.time_s = static_cast<double>(s.frames.size()) / s.fps;
    stats.sharpness = laplacian_variance(gray, s.width, s.height);
    stats.mean_luma = cv::mean(frame)[0];
    const auto pixels = static_cast<double>(frame.total());
    cv::Mat mask;
    cv::compare(frame, kDarkLuma, mask, cv::CMP_LE);
    stats.dark_fraction = cv::countNonZero(mask) / pixels;
    cv::compare(frame, kBrightLuma, mask, cv::CMP_GE);
    stats.bright_fraction = cv::countNonZero(mask) / pixels;

    cv::Mat as_float;
    frame.convertTo(as_float, CV_64F);
    const cv::Mat hist = histogram(frame);
    if (!s.previous_float.empty()) {
        double response = 0.0;
        const cv::Point2d shift = cv::phaseCorrelate(s.previous_float, as_float, s.window, &response);
        stats.dx = shift.x;
        stats.dy = shift.y;
        stats.motion_confidence = response;
        const double hist_distance = cv::compareHist(s.previous_hist, hist, cv::HISTCMP_BHATTACHARYYA);
        // Compare after undoing the camera move, so a quick pan is not mistaken for a cut.
        int ox = 0;
        int oy = 0;
        if (response >= kMinShiftResponse) {
            ox = static_cast<int>(std::lround(shift.x));
            oy = static_cast<int>(std::lround(shift.y));
        }
        const int w = s.width - std::abs(ox);
        const int h = s.height - std::abs(oy);
        double mad = 1.0;
        if (w > s.width / 2 && h > s.height / 2) {
            const cv::Rect now(std::max(ox, 0), std::max(oy, 0), w, h);
            const cv::Rect before(std::max(-ox, 0), std::max(-oy, 0), w, h);
            cv::Mat diff;
            cv::absdiff(frame(now), s.previous_gray(before), diff);
            mad = std::min(1.0, cv::mean(diff)[0] / 255.0 * kDiffScale);
        }
        stats.cut_score = std::clamp(kHistWeight * hist_distance + kDiffWeight * mad, 0.0, 1.0);
    }
    s.previous_float = as_float;
    s.previous_gray = frame.clone();
    s.previous_hist = hist;
    s.frames.push_back(stats);
    return stats;
}

void FrameAnalyzer::feed(std::span<const char> bytes) {
    auto& pending = impl_->pending;
    pending.insert(pending.end(), bytes.begin(), bytes.end());
    const std::size_t size = frame_bytes();
    std::size_t offset = 0;
    while (pending.size() - offset >= size) {
        add(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(pending.data()) + offset,  // NOLINT
                                          size));
        offset += size;
    }
    pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(offset));
}

FrameSize analysis_frame_size(int display_width, int display_height) {
    if (display_width <= 0 || display_height <= 0) {
        return {kAnalysisLongSide, kAnalysisLongSide * 9 / 16};  // NOLINT
    }
    const auto even = [](double v) { return std::max(2, static_cast<int>(std::lround(v / 2.0)) * 2); };
    if (display_width >= display_height) {
        return {kAnalysisLongSide, even(kAnalysisLongSide * static_cast<double>(display_height) / display_width)};
    }
    return {even(kAnalysisLongSide * static_cast<double>(display_width) / display_height), kAnalysisLongSide};
}

double laplacian_variance(std::span<const std::uint8_t> gray, int width, int height) {
    const cv::Mat frame = wrap(gray, width, height);
    cv::Mat lap;
    cv::Laplacian(frame, lap, CV_64F);
    cv::Scalar mean;
    cv::Scalar stddev;
    cv::meanStdDev(lap, mean, stddev);
    return stddev[0] * stddev[0];
}

}  // namespace tc
