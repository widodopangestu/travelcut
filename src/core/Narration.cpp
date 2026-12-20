#include "core/Narration.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <set>

namespace tc {

namespace {

constexpr double kStep = 0.5;              // seconds between candidate picture starts
constexpr double kSpeechWeight = 10.0;     // a second of speech under the voice costs this much
constexpr double kReuseWeight = 3.0;       // a second already shown elsewhere in the plan
constexpr double kOtherSectionCost = 2.0;  // a clip the section does not show yet
constexpr double kEps = 1e-6;

std::string segment_id(std::string_view take_id) {
    return "narasi-" + std::string(take_id);
}

double overlap(double a0, double a1, double b0, double b1) {
    return std::max(0.0, std::min(a1, b1) - std::max(a0, b0));
}

}  // namespace

std::string narration_slot_label(models::NarrationSlot slot) {
    switch (slot) {
    case models::NarrationSlot::Intro:
        return "Intro";
    case models::NarrationSlot::CostRecap:
        return "Rekap biaya";
    case models::NarrationSlot::Closing:
        return "Penutup";
    case models::NarrationSlot::Other:
        break;
    }
    return "Lainnya";
}

std::string next_take_id(const models::NarrationList& list, models::NarrationSlot slot) {
    const std::string base = nlohmann::json(slot).get<std::string>();
    // Always above the highest number in use, so a new take never looks like an older one.
    int highest = 0;
    const std::string prefix = base + "-";
    for (const auto& t : list.takes) {
        if (t.id.starts_with(prefix)) {
            const auto number = std::string_view(t.id).substr(prefix.size());
            constexpr std::size_t kMaxDigits = 6;
            if (!number.empty() && number.size() <= kMaxDigits &&
                std::ranges::all_of(number, [](unsigned char c) { return std::isdigit(c) != 0; })) {
                highest = std::max(highest, std::stoi(std::string(number)));
            }
        }
    }
    return std::format("{}-{}", base, highest + 1);
}

const models::NarrationTake* find_take(const models::NarrationList& list, std::string_view id) {
    const auto it = std::ranges::find_if(list.takes, [&](const auto& t) { return t.id == id; });
    return it == list.takes.end() ? nullptr : &*it;
}

std::optional<BrollPick> pick_broll(const models::ClipList& clips, const models::Transcript* transcript,
                                    const models::EditPlan& plan, std::string_view section_id, double duration) {
    std::set<std::string> in_section;
    for (const auto& section : plan.sections) {
        if (section.id != section_id) {
            continue;
        }
        for (const auto& seg : section.segments) {
            in_section.insert(seg.clip_id);
        }
    }
    std::optional<BrollPick> best;
    double best_cost = 0.0;
    for (const auto& clip : clips.clips) {
        if (clip.duration_s + kEps < duration || clip.width <= 0) {
            continue;
        }
        std::vector<std::pair<double, double>> speech;
        if (transcript != nullptr) {
            for (const auto& tc : transcript->clips) {
                if (tc.clip_id != clip.id) {
                    continue;
                }
                for (const auto& s : tc.segments) {
                    speech.emplace_back(s.start_s, s.end_s);
                }
            }
        }
        std::vector<std::pair<double, double>> used;
        for (const auto& section : plan.sections) {
            for (const auto& seg : section.segments) {
                if (seg.clip_id == clip.id && seg.kind == models::SegmentKind::Clip) {
                    used.emplace_back(seg.start_s, seg.end_s);
                }
            }
        }
        const double base = in_section.contains(clip.id) ? 0.0 : kOtherSectionCost;
        const double last_start = clip.duration_s - duration;
        const auto steps = static_cast<int>(std::floor((last_start + kEps) / kStep));
        for (int step = 0; step <= steps; ++step) {
            const double start = step * kStep;
            const double end = start + duration;
            double talk = 0.0;
            for (const auto& [a, b] : speech) {
                talk += overlap(start, end, a, b);
            }
            double reuse = 0.0;
            for (const auto& [a, b] : used) {
                reuse += overlap(start, end, a, b);
            }
            const double cost = base + kSpeechWeight * talk + kReuseWeight * reuse;
            if (!best || cost < best_cost - kEps) {
                best = BrollPick{clip.id, start, end, talk};
                best_cost = cost;
            }
        }
    }
    return best;
}

NarrationPlace default_place(const models::EditPlan& plan, models::NarrationSlot slot,
                             const std::optional<std::string>& cost_section) {
    if (plan.sections.empty()) {
        return {};
    }
    const auto& first_after_hook = plan.sections.size() > 1 ? plan.sections[1] : plan.sections.front();
    switch (slot) {
    case models::NarrationSlot::CostRecap:
        if (cost_section && std::ranges::any_of(plan.sections, [&](const auto& s) { return s.id == *cost_section; })) {
            return {*cost_section, 0};
        }
        return {plan.sections.back().id, 0};
    case models::NarrationSlot::Closing:
        return {plan.sections.back().id, 0};
    case models::NarrationSlot::Intro:
    case models::NarrationSlot::Other:
        break;
    }
    return {first_after_hook.id, 0};
}

std::optional<NarrationPlace> narration_place(const models::EditPlan& plan, std::string_view take_id) {
    for (const auto& section : plan.sections) {
        for (std::size_t i = 0; i < section.segments.size(); ++i) {
            const auto& seg = section.segments[i];
            if (seg.kind == models::SegmentKind::Narration && seg.narration_id == take_id) {
                return NarrationPlace{section.id, i};
            }
        }
    }
    return std::nullopt;
}

bool remove_narration(models::EditPlan& plan, std::string_view take_id) {
    bool removed = false;
    for (auto& section : plan.sections) {
        const auto n = std::erase_if(section.segments, [&](const auto& seg) {
            return seg.kind == models::SegmentKind::Narration && seg.narration_id == take_id;
        });
        removed = removed || n > 0;
    }
    return removed;
}

Result<void> place_narration(models::EditPlan& plan, const models::NarrationTake& take, const NarrationPlace& place,
                             const BrollPick& picture) {
    const auto section = std::ranges::find_if(plan.sections, [&](const auto& s) { return s.id == place.section_id; });
    if (section == plan.sections.end()) {
        return make_error(ErrorCode::NotFound, "Bagian \"" + place.section_id + "\" tidak ada di rencana edit.");
    }
    // Moving inside the same section: the position counts without the old segment.
    const auto own = static_cast<std::size_t>(
        std::ranges::count_if(section->segments, [&](const auto& s) { return s.narration_id == take.id; }));
    const std::size_t room = section->segments.size() - own;
    if (place.position > room) {
        return make_error(ErrorCode::InvalidArgument, std::format("Posisi {} tidak ada; bagian \"{}\" punya {} segmen.",
                                                                  place.position + 1, place.section_id, room));
    }
    remove_narration(plan, take.id);
    models::Segment seg;
    seg.id = segment_id(take.id);
    seg.kind = models::SegmentKind::Narration;
    seg.clip_id = picture.clip_id;
    seg.start_s = picture.start_s;
    seg.end_s = picture.end_s;
    seg.reason = "Narasi " + narration_slot_label(take.slot) + (take.label.empty() ? "" : ": " + take.label);
    seg.narration_id = take.id;
    section->segments.insert(section->segments.begin() + static_cast<std::ptrdiff_t>(place.position), std::move(seg));
    return {};
}

}  // namespace tc
