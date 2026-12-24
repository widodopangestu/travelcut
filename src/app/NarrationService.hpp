#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"
#include "services/ProcessRunner.hpp"
#include "stages/PlanStage.hpp"

namespace tc {

// Voiceovers of a project (Fase 13): recordings in work/<project>/narration/, listed in
// narration.json, placed in an edit plan as narration segments.

struct NarrationInput {
    models::NarrationSlot slot{models::NarrationSlot::Other};
    std::string label;
    models::NoiseFilter filter{models::NoiseFilter::Afftdn};
    std::string extension;  // of the recording as uploaded: "webm", "ogg", "m4a", "wav", ...
};

// Recording formats a browser or phone produces.
bool narration_extension_allowed(std::string_view extension);

// narration.json, or an empty list when there is none yet.
Result<models::NarrationList> load_narration(const Paths& paths, const std::string& project);

// Speech level of the project's clips (median over the clips with the most speech), measured
// once and kept in narration.json; kNarrationFallbackLufs when no clip has speech.
Result<double> narration_reference_lufs(const Paths& paths, const Config& config, IProcessRunner& process,
                                        const std::string& project, models::NarrationList& list);

// Saves the recording (`bytes`), cleans it and matches its level to the clips' speech.
Result<models::NarrationTake> add_narration(const Paths& paths, const Config& config, IProcessRunner& process,
                                            const std::string& project, const NarrationInput& input,
                                            std::string_view bytes);

// The same with another noise filter (from the kept original). Placed segments follow the new
// length when their clip allows it.
Result<models::NarrationTake> reprocess_narration(const Paths& paths, const Config& config, IProcessRunner& process,
                                                  const std::string& project, const std::string& take_id,
                                                  models::NoiseFilter filter);

// Removes the recording, its files and its segments in every edit plan of the project.
Result<void> delete_narration(const Paths& paths, const std::string& project, const std::string& take_id);

struct NarrationPlacement {
    std::string format;  // video output; empty = the project's format
    std::optional<std::string> section_id;
    std::optional<std::size_t> position;
    std::optional<std::string> clip_id;  // picture; empty = keep the current one or pick a quiet one
    std::optional<double> start_s;
};

// Puts the take into the plan (or moves it), tidies the section lengths around it and saves the
// plan. Returns the plan with what is still wrong with it.
Result<PlanCheck> place_narration_take(const Paths& paths, const std::string& project, const std::string& take_id,
                                       const NarrationPlacement& placement);

Result<PlanCheck> unplace_narration_take(const Paths& paths, const std::string& project, const std::string& take_id,
                                         const std::string& format);

}  // namespace tc
