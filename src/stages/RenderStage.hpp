#pragma once

#include <functional>

#include "services/FFmpeg.hpp"
#include "services/GpuScheduler.hpp"
#include "services/PersonDetector.hpp"
#include "services/RenderArgs.hpp"
#include "services/SystemProbe.hpp"
#include "stages/IStage.hpp"

namespace tc {

struct RenderOptions {
    bool preview{false};
    std::string format;                  // empty: the project's format
    std::optional<bool> burn_subtitles;  // empty: config render.burn_subtitles
};

// Disk space a render needs (intermediate files included), with a margin.
std::uint64_t render_disk_estimate(double duration_s, bool preview);

// Tahap 6: renders the edit plan with its music to output/<project>.<format>[.preview].mp4.
// Every segment becomes an intermediate file named after its inputs, so an interrupted or
// re-edited render reuses what is still valid. Sections are joined with a cross-fade, music is
// ducked under speech, loudness goes to -14 LUFS in two passes, and every metadata tag (GPS
// included) is removed. The timeline is written to render.<format>[.preview].json.
class RenderStage final : public IStage {
public:
    // `detector`: finds people for the 9:16 crop; empty = OpenCV DNN with the model of config.shorts.
    RenderStage(IProcessRunner& process, const ISystemProbe& system, GpuScheduler* gpu, RenderOptions options,
                PersonDetectorFactory detector = {})
        : process_(process), system_(system), gpu_(gpu), options_(std::move(options)), detector_(std::move(detector)) {}

    [[nodiscard]] std::string_view name() const override { return "render"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    Result<VideoEncoder> pick_encoder(const StageContext& ctx, FFmpegRunner& ffmpeg) const;

    IProcessRunner& process_;
    const ISystemProbe& system_;
    GpuScheduler* gpu_;
    RenderOptions options_;
    PersonDetectorFactory detector_;
};

}  // namespace tc
