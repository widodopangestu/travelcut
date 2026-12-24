#include "core/ThumbnailPicker.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace tc {

namespace {

constexpr double kStarBonus = 5.0;
constexpr double kMinGap = 2.0;  // seconds between two frames of the same clip

bool major_problem(const models::Scene& s) {
    return std::ranges::any_of(s.issues, [](const auto& i) { return i.severity == models::IssueSeverity::Major; });
}

}  // namespace

std::vector<ThumbnailFrame> pick_thumbnail_frames(const models::EditPlan& plan, const models::SceneList* scenes,
                                                  int count) {
    std::vector<ThumbnailFrame> candidates;
    for (const auto& section : plan.sections) {
        for (const auto& seg : section.segments) {
            bool found = false;
            if (scenes != nullptr) {
                for (const auto& sc : scenes->scenes) {
                    if (sc.clip_id != seg.clip_id || sc.end_s <= seg.start_s || sc.start_s >= seg.end_s ||
                        major_problem(sc)) {
                        continue;
                    }
                    const double base = sc.scores ? sc.scores->beauty + sc.scores->family + sc.scores->moment : 0.0;
                    for (const auto& k : sc.keyframes) {
                        if (k.blurry || k.time_s < seg.start_s || k.time_s > seg.end_s) {
                            continue;
                        }
                        candidates.push_back(
                            {seg.clip_id, k.time_s, base + (sc.starred ? kStarBonus : 0.0), section.id});
                        found = true;
                    }
                }
            }
            if (!found) {
                candidates.push_back({seg.clip_id, (seg.start_s + seg.end_s) / 2.0, 0.0, section.id});
            }
        }
    }
    std::ranges::stable_sort(candidates, [](const auto& a, const auto& b) { return a.score > b.score; });

    std::vector<ThumbnailFrame> out;
    const auto too_close = [&](const ThumbnailFrame& c) {
        return std::ranges::any_of(
            out, [&](const auto& o) { return o.clip_id == c.clip_id && std::abs(o.time_s - c.time_s) < kMinGap; });
    };
    // Pass 1: one per section and clip; pass 2: one per clip; pass 3: anything not too close.
    for (int pass = 0; pass < 3 && static_cast<int>(out.size()) < count; ++pass) {
        for (const auto& c : candidates) {
            if (static_cast<int>(out.size()) >= count) {
                break;
            }
            const bool same_section =
                std::ranges::any_of(out, [&](const auto& o) { return o.section_id == c.section_id; });
            const bool same_clip = std::ranges::any_of(out, [&](const auto& o) { return o.clip_id == c.clip_id; });
            if (too_close(c) || (pass == 0 && (same_section || same_clip)) || (pass == 1 && same_clip)) {
                continue;
            }
            out.push_back(c);
        }
    }
    return out;
}

std::size_t utf8_length(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));  // NOLINT
}

std::string upper_ascii(std::string_view text) {
    std::string out(text);
    for (auto& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::string limit_words(std::string_view text, int max_words) {
    std::istringstream in{std::string(text)};
    std::string out;
    int n = 0;
    for (std::string w; n < max_words && in >> w; ++n) {
        out += (out.empty() ? "" : " ") + w;
    }
    return out;
}

}  // namespace tc
