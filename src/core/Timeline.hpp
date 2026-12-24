#pragma once

#include <string>
#include <vector>

#include "core/Models.hpp"
#include "core/Subtitles.hpp"

namespace tc {

// Where each section and segment lands in the rendered video. Sections are joined with a
// cross-fade of `transition_s`, so each later section starts that much earlier; segments inside
// a section are hard cuts.
struct Timeline {
    double transition_s{0.0};  // actually used (shortened when a section is too short)
    double duration_s{0.0};
    std::vector<models::RenderedSection> sections;
    std::vector<models::RenderedSegment> segments;
};

Timeline make_timeline(const models::EditPlan& plan, double transition_s);

// Subtitle cues for the rendered video: the speech inside each clip segment, moved to the
// segment's place in the timeline. Narration segments get none (the recording is not transcribed).
std::vector<SubtitleCue> timeline_cues(const models::EditPlan& plan, const Timeline& timeline,
                                       const models::Transcript& transcript, const SubtitleOptions& options);

}  // namespace tc
