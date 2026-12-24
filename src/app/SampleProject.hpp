#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"
#include "services/ProcessRunner.hpp"

namespace tc {

// The example project of the first-run tour. Its footage is FICTITIOUS: synthetic test
// pictures and tones made by ffmpeg (testsrc2, smptehdbars, mandelbrot + sine), written to
// <DATA>/contoh/footage. It never uses the user's own footage unless asked (samples_dir).
inline constexpr const char* kSampleProjectId = "contoh-pantai";
inline constexpr const char* kSamplesProjectId = "contoh-samples";

struct SampleClip {
    std::string file;    // "01-pantai.mp4"
    std::string source;  // lavfi video source
    int tone_hz{0};
    std::string recorded_at;
};

// The three synthetic clips, in recording order.
const std::vector<SampleClip>& sample_clips();

// ffmpeg command for one synthetic clip (golden file test).
std::vector<std::string> sample_clip_args(const ToolsConfig& tools, const SampleClip& clip,
                                          const std::filesystem::path& output);

// Folder with the clips; made on first use, reused afterwards.
std::filesystem::path sample_footage_dir(const Paths& paths);

// Creates (or returns, when it already exists) the example project. With `samples_dir` the
// project uses that folder of real footage (read-only) instead of synthetic clips.
Result<models::Project> create_sample_project(const Paths& paths, IProcessRunner& process, const ToolsConfig& tools,
                                              const std::optional<std::filesystem::path>& samples_dir = std::nullopt);

// "<repo>/samples" style folder next to the working directory when it holds videos.
std::optional<std::filesystem::path> find_samples_dir(const std::filesystem::path& base);

}  // namespace tc
