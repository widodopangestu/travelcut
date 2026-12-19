#include "services/PersonDetector.hpp"

#include <algorithm>

#include <opencv2/core/mat.hpp>
#include <opencv2/dnn.hpp>

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr int kInputSize = 300;  // SSD MobileNet input
constexpr int kFields = 7;       // [image, class, confidence, x1, y1, x2, y2]

class DnnPersonDetector final : public IPersonDetector {
public:
    DnnPersonDetector(const cv::dnn::Net& net, int class_id, double min_confidence)
        : net_(net), class_id_(class_id), min_confidence_(min_confidence) {}

    Result<std::vector<PersonBox>> detect(const cv::Mat& bgr) override {
        if (bgr.empty()) {
            return std::vector<PersonBox>{};
        }
        try {
            const cv::Mat blob = cv::dnn::blobFromImage(bgr, 1.0, cv::Size(kInputSize, kInputSize), cv::Scalar(),
                                                        /*swapRB=*/true, /*crop=*/false);
            net_.setInput(blob);
            const cv::Mat out = net_.forward();
            const cv::Mat rows(static_cast<int>(out.total() / kFields), kFields, CV_32F,
                               const_cast<float*>(out.ptr<float>()));  // NOLINT(cppcoreguidelines-pro-type-const-cast)
            std::vector<PersonBox> people;
            for (int i = 0; i < rows.rows; ++i) {
                const auto* r = rows.ptr<float>(i);
                if (static_cast<int>(r[1]) != class_id_ || r[2] < min_confidence_) {  // NOLINT
                    continue;
                }
                const double x1 = std::clamp<double>(r[3], 0.0, 1.0);  // NOLINT
                const double y1 = std::clamp<double>(r[4], 0.0, 1.0);  // NOLINT
                const double x2 = std::clamp<double>(r[5], 0.0, 1.0);  // NOLINT
                const double y2 = std::clamp<double>(r[6], 0.0, 1.0);  // NOLINT
                if (x2 > x1 && y2 > y1) {
                    people.push_back({x1, y1, x2 - x1, y2 - y1, r[2]});  // NOLINT
                }
            }
            return people;
        } catch (const cv::Exception& e) {
            return make_error(ErrorCode::Process, "Deteksi orang gagal.", e.what());
        }
    }

private:
    cv::dnn::Net net_;
    int class_id_;
    double min_confidence_;
};

}  // namespace

Result<std::pair<fs::path, fs::path>> person_model_files(const fs::path& models_dir, const ShortsConfig& config) {
    if (config.person_model.empty()) {
        return make_error(ErrorCode::NotFound, "Model deteksi orang tidak diatur (shorts.person_model kosong).");
    }
    const auto model = models_dir / config.person_model;
    const auto extra = config.person_model_config.empty() ? fs::path() : models_dir / config.person_model_config;
    std::error_code ec;
    if (!fs::is_regular_file(model, ec) || (!extra.empty() && !fs::is_regular_file(extra, ec))) {
        return make_error(ErrorCode::NotFound,
                          "Model deteksi orang belum ada di " + models_dir.string() +
                              ", jadi crop Shorts di tengah. Cara mengunduhnya ada di docs/panduan/09-format-tema.md.");
    }
    return std::pair{model, extra};
}

PersonDetectorFactory dnn_person_detector(const fs::path& models_dir, const ShortsConfig& config) {
    return [models_dir, config]() -> Result<std::unique_ptr<IPersonDetector>> {
        auto files = person_model_files(models_dir, config);
        if (!files) {
            return tl::unexpected(files.error());
        }
        try {
            auto net = cv::dnn::readNet(files->first.string(), files->second.string());
            if (net.empty()) {
                return make_error(ErrorCode::Process,
                                  "Model deteksi orang tidak bisa dibaca: " + files->first.string());
            }
            return std::unique_ptr<IPersonDetector>(
                std::make_unique<DnnPersonDetector>(std::move(net), config.person_class_id, config.min_confidence));
        } catch (const cv::Exception& e) {
            return make_error(ErrorCode::Process,
                              "Model deteksi orang tidak bisa dibaca: " + files->first.string() +
                                  ". Unduh ulang filenya (lihat docs/panduan/09-format-tema.md).",
                              e.what());
        }
    };
}

}  // namespace tc
