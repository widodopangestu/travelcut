#pragma once

#include <string>
#include <vector>

#include "core/FootageQuality.hpp"
#include "core/Models.hpp"
#include "services/ProcessRunner.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/IStage.hpp"

namespace tc {

constexpr std::string_view kVisionTask = "vision_keyframe";
constexpr std::size_t kMaxSpeechChars = 300;

// Words spoken inside [start_s, end_s) of a clip, at most kMaxSpeechChars characters.
std::string speech_in_range(const models::Transcript* transcript, const std::string& clip_id, double start_s,
                            double end_s);

// Scene id: "<clip id>-s01", "<clip id>-s02", ...
std::string scene_id(const std::string& clip_id, std::size_t index);

// True when the scene still needs an LLM description: no description yet and at least one
// sharp keyframe (blurry frames are never sent).
bool needs_description(const models::Scene& scene);

// Tahap 3: per clip, splits the proxy into scenes, checks footage quality (shake, blur,
// exposure, wind/waves/clipping, length, orientation), saves 1–3 keyframes per scene
// (768 px JPEG) and lets the vision model describe, categorise and score each scene.
// Writes work/<project>/scenes.json after every clip and every description, so it resumes.
// Quality checks never need the LLM: if Ollama is unreachable they are still saved.
class AnalyzeStage final : public IStage {
public:
    AnalyzeStage(IProcessRunner& process, LlmProviderFactory llm, QualityThresholds thresholds = {})
        : process_(process), llm_(std::move(llm)), thresholds_(thresholds) {}

    [[nodiscard]] std::string_view name() const override { return "analyze"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    IProcessRunner& process_;
    LlmProviderFactory llm_;
    QualityThresholds thresholds_;
};

}  // namespace tc
