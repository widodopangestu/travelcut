#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

#include "core/Error.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SpeechEngine.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Creates the speech engine only when a clip actually needs transcribing (loading a whisper
// model takes seconds and gigabytes).
using SpeechEngineFactory = std::function<Result<std::unique_ptr<ISpeechEngine>>()>;

// Reads raw little-endian 32-bit float samples (ffmpeg -f f32le).
Result<std::vector<float>> read_f32_samples(const std::filesystem::path& file);

// Tahap 2: per clip, extracts 16 kHz mono audio, skips silence (VAD), transcribes the speech
// with timestamps per word, fixes names with data/glossary.yaml and writes
// work/<project>/transcript.json plus work/<project>/subtitles/<clip>.srt.
// Resumable: clips already in transcript.json are not transcribed again.
class TranscribeStage final : public IStage {
public:
    TranscribeStage(IProcessRunner& process, SpeechEngineFactory engine_factory)
        : process_(process), engine_factory_(std::move(engine_factory)) {}

    [[nodiscard]] std::string_view name() const override { return "transcribe"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    IProcessRunner& process_;
    SpeechEngineFactory engine_factory_;
};

}  // namespace tc
