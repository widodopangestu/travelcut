#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

#include "core/Config.hpp"
#include "core/CropPath.hpp"
#include "core/Error.hpp"

namespace cv {
class Mat;  // OpenCV stays a private dependency of travelcut_core
}  // namespace cv

namespace tc {

// Finds people in a frame (for the 9:16 crop of Shorts).
class IPersonDetector {
public:
    IPersonDetector() = default;
    virtual ~IPersonDetector() = default;
    IPersonDetector(const IPersonDetector&) = delete;
    IPersonDetector& operator=(const IPersonDetector&) = delete;
    IPersonDetector(IPersonDetector&&) = delete;
    IPersonDetector& operator=(IPersonDetector&&) = delete;

    virtual Result<std::vector<PersonBox>> detect(const cv::Mat& bgr) = 0;
};

// Makes the detector on first use; NotFound when the model files are missing (the crop then
// stays in the middle).
using PersonDetectorFactory = std::function<Result<std::unique_ptr<IPersonDetector>>()>;

// The model files of config.shorts in <DATA>/models, or NotFound with what to download.
Result<std::pair<std::filesystem::path, std::filesystem::path>> person_model_files(
    const std::filesystem::path& models_dir, const ShortsConfig& config);

// OpenCV DNN with an SSD detector (TensorFlow .pb + .pbtxt, Caffe .caffemodel + .prototxt or an
// ONNX file with SSD output [1,1,N,7]); keeps boxes of `person_class_id` above min_confidence.
PersonDetectorFactory dnn_person_detector(const std::filesystem::path& models_dir, const ShortsConfig& config);

}  // namespace tc
