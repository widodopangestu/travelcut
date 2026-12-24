#pragma once

#include <optional>
#include <string>
#include <vector>

namespace tc {

// A person found in a frame, as fractions of the frame (0..1).
struct PersonBox {
    double x{0.0};
    double y{0.0};
    double width{0.0};
    double height{0.0};
    double confidence{0.0};
};

// Detections of one sampled frame of a segment; `t_s` from the segment start.
struct CropSample {
    double t_s{0.0};
    std::vector<PersonBox> people;
};

// Horizontal centre of the crop window at a time, as a fraction of the source width.
struct CropKey {
    double t_s{0.0};
    double center{0.5};
};

constexpr double kCropMaxSpeed = 0.12;  // window moves at most 12% of the frame width per second

// Where the people are in one frame: the confidence- and size-weighted centre of everyone, or
// the most prominent person when the group does not fit in the window. Empty when nobody.
std::optional<double> people_center(const std::vector<PersonBox>& people, double window);

// The crop window centre over a segment: follows the people, holds still while nobody is seen,
// stays in the middle when nobody is seen at all, smoothed and limited to kCropMaxSpeed so the
// picture does not jump, and clamped so the window (`window` = crop width / source width) stays
// inside the frame. Keys are in time order; a single key means a still crop.
std::vector<CropKey> crop_path(const std::vector<CropSample>& samples, double window);

// ffmpeg crop x expression (pixels in a frame `scaled_width` wide, window `out_width` wide):
// a constant, or straight lines between the keys as a function of t.
std::string crop_x_expression(const std::vector<CropKey>& keys, int scaled_width, int out_width);

}  // namespace tc
