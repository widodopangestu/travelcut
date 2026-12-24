#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/Models.hpp"

namespace tc {

struct SpeechOptions {
    std::string language{"id"};
    std::string initial_prompt;
    int threads{0};  // 0 = automatic
};

// Speech-to-text on 16 kHz mono float samples. Times in the result are relative to the first
// sample. Implemented by WhisperEngine; tests use a fake.
class ISpeechEngine {
public:
    ISpeechEngine() = default;
    virtual ~ISpeechEngine() = default;
    ISpeechEngine(const ISpeechEngine&) = delete;
    ISpeechEngine& operator=(const ISpeechEngine&) = delete;
    ISpeechEngine(ISpeechEngine&&) = delete;
    ISpeechEngine& operator=(ISpeechEngine&&) = delete;

    // Model name recorded in transcript.json.
    [[nodiscard]] virtual std::string model_name() const = 0;
    virtual Result<std::vector<models::TranscriptSegment>> transcribe(std::span<const float> samples,
                                                                      const SpeechOptions& options,
                                                                      const std::function<void(double)>& on_percent,
                                                                      std::stop_token stop) = 0;
};

// whisper.cpp, loaded once from a ggml model file. Uses the GPU backend it was built with
// (Vulkan/CUDA) when available, otherwise the CPU.
Result<std::unique_ptr<ISpeechEngine>> make_whisper_engine(const std::filesystem::path& model_file);

}  // namespace tc
