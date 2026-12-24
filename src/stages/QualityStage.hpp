#pragma once

#include "services/FFmpeg.hpp"
#include "stages/IStage.hpp"

namespace tc {

struct QualityOptions {
    bool preview{false};  // check the preview render instead of the final one
    std::string format;   // empty: the project's main format
};

// Tahap 9 (Fase 6B): checks the rendered video, its subtitles, chapters, titles, thumbnails and
// music licences against data/quality.yaml, without an LLM, and saves quality_report.json.
// Red findings do not fail the stage; they block the status "siap_upload".
class QualityStage final : public IStage {
public:
    explicit QualityStage(IProcessRunner& process, QualityOptions options = {})
        : process_(process), options_(std::move(options)) {}

    [[nodiscard]] std::string_view name() const override { return "check"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    IProcessRunner& process_;
    QualityOptions options_;
};

// The report is current: it checked this render, and nothing it read changed since.
bool quality_report_current(const Paths& paths, const std::string& project, const std::string& format, bool preview);

}  // namespace tc
