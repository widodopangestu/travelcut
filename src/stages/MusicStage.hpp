#pragma once

#include "core/Models.hpp"
#include "services/FFmpeg.hpp"
#include "stages/IStage.hpp"
#include "stages/PlanStage.hpp"

namespace tc {

// Fingerprint of an edit plan, stored in music.json and render.*.json to notice edits.
std::string plan_fingerprint(const models::EditPlan& plan);

// Resolves a library entry to its file: absolute as written, otherwise inside music/library/.
std::filesystem::path track_path(const Paths& paths, const models::MusicTrack& track);

// Tahap 5: picks a song per story section from music/music_library.json (mood, length, songs
// used recently) and writes music.json; data/music_history.json remembers the choice. Without
// songs the video is rendered without music (a warning, not an error).
class MusicStage final : public IStage {
public:
    explicit MusicStage(IProcessRunner& process, std::string format = "")
        : process_(process), format_(std::move(format)) {}

    [[nodiscard]] std::string_view name() const override { return "music"; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    IProcessRunner& process_;
    std::string format_;
};

// Loads the plan for `format` and refuses an invalid one with the list of problems.
Result<PlanCheck> load_valid_plan(const Paths& paths, const PlanInputs& inputs);

}  // namespace tc
