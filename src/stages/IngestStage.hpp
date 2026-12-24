#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Video files ingest picks up (case-insensitive).
bool is_supported_video(const std::filesystem::path& file);

// Every supported video under the input folders, sorted by path. Hidden files and folders
// (".x", "._x" from macOS) are skipped.
std::vector<std::filesystem::path> find_videos(const std::vector<std::filesystem::path>& input_dirs);

// Disk space ingest and transcribe need: 540p proxies, the temporary speech audio of the
// longest clip, and a fixed margin for logs and JSON.
std::uint64_t estimate_work_bytes(const std::vector<double>& durations_s);

// Tahap 1: reads metadata with ffprobe, orders clips chronologically (with per-camera clock
// offsets from project.json) and makes a 540p proxy per clip. Input folders are only read.
// Output: work/<project>/clips.json and work/<project>/proxy/<clip>.mp4.
class IngestStage final : public IStage {
public:
    IngestStage(IProcessRunner& process, const ISystemProbe& system) : process_(process), system_(system) {}

    [[nodiscard]] std::string_view name() const override { return "ingest"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    IProcessRunner& process_;
    const ISystemProbe& system_;
};

}  // namespace tc
