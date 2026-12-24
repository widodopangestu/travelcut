#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/Error.hpp"
#include "core/Models.hpp"

namespace tc {

constexpr double kNarrationMaxSeconds = 180.0;    // a voiceover longer than this is not a voiceover
constexpr double kNarrationFallbackLufs = -18.0;  // when the clips have no measurable speech
constexpr double kNarrationMinLufs = -30.0;       // reference levels are kept in this range
constexpr double kNarrationMaxLufs = -12.0;

// "Intro", "Rekap biaya", "Penutup", "Lainnya".
std::string narration_slot_label(models::NarrationSlot slot);

// "intro-1", "intro-2", ...: the first free id for the slot.
std::string next_take_id(const models::NarrationList& list, models::NarrationSlot slot);

const models::NarrationTake* find_take(const models::NarrationList& list, std::string_view id);

// The picture under a voiceover: a stretch of one clip.
struct BrollPick {
    std::string clip_id;
    double start_s{0.0};
    double end_s{0.0};
    double speech_s{0.0};  // seconds of speech in the clip under the voiceover (turned down)
};

// The quietest stretch of `duration` seconds: little speech, not used elsewhere in the plan,
// preferably from a clip the section already shows. Empty when no clip is long enough.
std::optional<BrollPick> pick_broll(const models::ClipList& clips, const models::Transcript* transcript,
                                    const models::EditPlan& plan, std::string_view section_id, double duration);

struct NarrationPlace {
    std::string section_id;
    std::size_t position{0};  // index in the section's segments (0 = before the first)
};

// Where a slot goes by default:
//   intro        start of the section after the hook (the first section if there is only one)
//   rekap_biaya  start of the section that shows the cost card (`cost_section`), else the last
//   penutup      start of the last section (its end is covered by the end screen)
//   lainnya      like intro
NarrationPlace default_place(const models::EditPlan& plan, models::NarrationSlot slot,
                             const std::optional<std::string>& cost_section);

// Puts (or moves) the take into the plan as a narration segment "narasi-<take id>" with the
// picture `picture`. Refuses an unknown section or a position past the end.
Result<void> place_narration(models::EditPlan& plan, const models::NarrationTake& take, const NarrationPlace& place,
                             const BrollPick& picture);

// Removes the take's segment; false when the plan does not use it.
bool remove_narration(models::EditPlan& plan, std::string_view take_id);

// Where the take is used in the plan, if anywhere.
std::optional<NarrationPlace> narration_place(const models::EditPlan& plan, std::string_view take_id);

}  // namespace tc
