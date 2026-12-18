#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace tc {

// Measurements of one sampled frame (8-bit gray, about 320 px on the long side).
struct FrameStats {
    double time_s{0.0};
    double sharpness{0.0};        // variance of the Laplacian; low = blurry
    double mean_luma{0.0};        // 0..255
    double dark_fraction{0.0};    // share of pixels <= kDarkLuma
    double bright_fraction{0.0};  // share of pixels >= kBrightLuma
    double dx{0.0};               // global motion since the previous frame, pixels
    double dy{0.0};
    double motion_confidence{0.0};  // phase-correlation response; < 0.1 = motion unknown
    double cut_score{0.0};          // 0..1 difference to the previous frame; high = likely cut
};

constexpr int kDarkLuma = 16;
constexpr int kBrightLuma = 250;
constexpr int kAnalysisLongSide = 320;
constexpr double kAnalysisFps = 6.0;

// Feeds frames in order and returns the measurements of each. Frames must all have the size
// given to the constructor.
class FrameAnalyzer {
public:
    FrameAnalyzer(int width, int height, double fps);
    ~FrameAnalyzer();
    FrameAnalyzer(const FrameAnalyzer&) = delete;
    FrameAnalyzer& operator=(const FrameAnalyzer&) = delete;
    FrameAnalyzer(FrameAnalyzer&&) noexcept;
    FrameAnalyzer& operator=(FrameAnalyzer&&) noexcept;

    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] std::size_t frame_bytes() const;

    FrameStats add(std::span<const std::uint8_t> gray);

    // Adds every complete frame in a raw byte stream (ffmpeg -f rawvideo -pix_fmt gray),
    // keeping a partial frame for the next call.
    void feed(std::span<const char> bytes);
    [[nodiscard]] const std::vector<FrameStats>& frames() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Analysis frame size for a video of the given display size: long side kAnalysisLongSide,
// both sides even.
struct FrameSize {
    int width{0};
    int height{0};
};
FrameSize analysis_frame_size(int display_width, int display_height);

// Variance of the Laplacian of an 8-bit gray image.
double laplacian_variance(std::span<const std::uint8_t> gray, int width, int height);

}  // namespace tc
