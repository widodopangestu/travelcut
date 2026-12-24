#pragma once

#include "services/FFmpeg.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Tahap 7: three 1280x720 thumbnails from the best frames of the edit plan, with short texts
// from the LLM (task thumbnail_text) in the colours and font of style.yaml, made with magick.
// Written to output/<project>.<format>.thumb-<n>.jpg and thumbnails.json.
class ThumbnailStage final : public IStage {
public:
    ThumbnailStage(IProcessRunner& process, LlmProviderFactory llm, std::string format = "")
        : process_(process), llm_(std::move(llm)), format_(std::move(format)) {}

    [[nodiscard]] std::string_view name() const override { return "thumbnail"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    IProcessRunner& process_;
    LlmProviderFactory llm_;
    std::string format_;
};

// Tahap 8: three titles, a description and tags from the LLM (task youtube_metadata); the
// program adds chapters from the rendered timeline and the music credits. Written to
// youtube.json and youtube.txt (ready to copy into YouTube Studio).
class MetadataStage final : public IStage {
public:
    explicit MetadataStage(LlmProviderFactory llm, std::string format = "")
        : llm_(std::move(llm)), format_(std::move(format)) {}

    [[nodiscard]] std::string_view name() const override { return "metadata"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    LlmProviderFactory llm_;
    std::string format_;
};

}  // namespace tc
