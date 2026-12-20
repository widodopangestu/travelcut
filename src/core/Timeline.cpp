#include "core/Timeline.hpp"

#include <algorithm>

namespace tc {

namespace {

constexpr double kMaxTransitionShare = 0.25;  // of the shortest section

double seg_len(const models::Segment& s) {
    return std::max(0.0, s.end_s - s.start_s);
}

}  // namespace

Timeline make_timeline(const models::EditPlan& plan, double transition_s) {
    Timeline t;
    std::vector<double> lengths;
    for (const auto& section : plan.sections) {
        double total = 0.0;
        for (const auto& s : section.segments) {
            total += seg_len(s);
        }
        lengths.push_back(total);
    }
    double transition = lengths.size() > 1 ? std::max(0.0, transition_s) : 0.0;
    for (const double l : lengths) {
        transition = std::min(transition, l * kMaxTransitionShare);
    }
    t.transition_s = transition;
    double start = 0.0;
    for (std::size_t i = 0; i < plan.sections.size(); ++i) {
        const auto& section = plan.sections[i];
        t.sections.push_back({section.id, section.chapter_title, start, start + lengths[i]});
        double at = start;
        for (const auto& s : section.segments) {
            t.segments.push_back({s.id, s.clip_id, at, at + seg_len(s)});
            at += seg_len(s);
        }
        start += lengths[i] - transition;
    }
    t.duration_s = t.sections.empty() ? 0.0 : t.sections.back().end_s;
    return t;
}

std::vector<SubtitleCue> timeline_cues(const models::EditPlan& plan, const Timeline& timeline,
                                       const models::Transcript& transcript, const SubtitleOptions& options) {
    std::vector<models::TranscriptSegment> moved;
    std::size_t index = 0;
    for (const auto& section : plan.sections) {
        for (const auto& seg : section.segments) {
            const double shift = timeline.segments.at(index++).start_s - seg.start_s;
            if (seg.kind != models::SegmentKind::Clip) {
                continue;  // a voiceover: the clip's own speech is turned down, not subtitled
            }
            const auto clip =
                std::ranges::find_if(transcript.clips, [&](const auto& c) { return c.clip_id == seg.clip_id; });
            if (clip == transcript.clips.end()) {
                continue;
            }
            for (const auto& ts : clip->segments) {
                models::TranscriptSegment out;
                if (ts.words.empty()) {
                    if (ts.start_s < seg.start_s || ts.end_s > seg.end_s) {
                        continue;  // without word times only whole sentences can be kept
                    }
                    out = ts;
                } else {
                    std::string text;
                    for (const auto& w : ts.words) {
                        if (w.start_s >= seg.start_s && w.end_s <= seg.end_s) {
                            out.words.push_back(w);
                            const auto first = w.text.find_first_not_of(' ');
                            if (first != std::string::npos) {
                                text += (text.empty() ? "" : " ") + w.text.substr(first);
                            }
                        }
                    }
                    if (out.words.empty()) {
                        continue;
                    }
                    out.text = text;
                    out.start_s = out.words.front().start_s;
                    out.end_s = out.words.back().end_s;
                }
                out.start_s += shift;
                out.end_s += shift;
                for (auto& w : out.words) {
                    w.start_s += shift;
                    w.end_s += shift;
                }
                moved.push_back(std::move(out));
            }
        }
    }
    std::ranges::stable_sort(moved, {}, &models::TranscriptSegment::start_s);
    return make_cues(moved, options);
}

}  // namespace tc
