#include "core/PlanValidator.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

namespace tc {

namespace {

constexpr double kEps = 1e-6;
constexpr double kOverlapTolerance = 0.5;
constexpr double kSameFrameS = 0.1;          // a cut skipping less than this is not visible
constexpr double kNarrationTolerance = 0.1;  // picture vs. recording length, in seconds
constexpr double kAimTolerance = 0.5;        // tidy aims for half the allowed deviation
constexpr int kMaxSnapSteps = 8;

std::string seconds(double s) {
    return std::format("{:.1f}", s);
}

std::string segment_label(const models::PlanSection& section, std::size_t index) {
    const auto& seg = section.segments[index];
    return std::format("Bagian \"{}\", segmen {} (klip {}, {}–{} dtk)", section.id, index + 1, seg.clip_id,
                       seconds(seg.start_s), seconds(seg.end_s));
}

const TimeRange* sentence_at(const PlanContext& ctx, const std::string& clip_id, double t) {
    const auto it = ctx.speech.find(clip_id);
    if (it == ctx.speech.end()) {
        return nullptr;
    }
    for (const auto& r : it->second) {
        if (t > r.start_s + kCutTolerance && t < r.end_s - kCutTolerance) {
            return &r;
        }
    }
    return nullptr;
}

double clip_duration(const PlanContext& ctx, const std::string& clip_id) {
    const auto it = ctx.clips.find(clip_id);
    return it == ctx.clips.end() ? 0.0 : it->second.duration_s;
}

std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Latest start of another segment of the same clip that begins at or after `end`.
double next_use(const models::EditPlan& plan, const models::Segment& self) {
    double limit = 1e18;  // NOLINT
    for (const auto& section : plan.sections) {
        for (const auto& s : section.segments) {
            if (&s != &self && s.clip_id == self.clip_id && s.start_s >= self.end_s - kEps) {
                limit = std::min(limit, s.start_s);
            }
        }
    }
    return limit;
}

double previous_use(const models::EditPlan& plan, const models::Segment& self) {
    double limit = 0.0;
    for (const auto& section : plan.sections) {
        for (const auto& s : section.segments) {
            if (&s != &self && s.clip_id == self.clip_id && s.end_s <= self.start_s + kEps) {
                limit = std::max(limit, s.end_s);
            }
        }
    }
    return limit;
}

bool both_clips(const models::Segment& a, const models::Segment& b) {
    return a.kind == models::SegmentKind::Clip && b.kind == models::SegmentKind::Clip && a.clip_id == b.clip_id;
}

// A hard cut between two pieces of the same clip that are close together, in either order.
bool is_jump_cut(const models::Segment& a, const models::Segment& b) {
    if (!both_clips(a, b)) {
        return false;
    }
    const double skipped = std::abs(b.start_s - a.end_s);
    const double apart = b.start_s >= a.end_s ? skipped : std::max(0.0, a.start_s - b.end_s);
    return skipped > kSameFrameS && apart < kJumpCutGapS;
}

bool can_join(const models::EditPlan& plan, const PlanContext& ctx, const models::Segment& a,
              const models::Segment& b) {
    if (!both_clips(a, b) || a.end_s <= a.start_s || b.end_s <= a.end_s) {
        return false;
    }
    const double gap = b.start_s - a.end_s;
    if (gap < -kOverlapTolerance || gap >= kJumpCutGapS || b.end_s - a.start_s > kMaxJoinedS) {
        return false;
    }
    if (a.location_text && b.location_text && *a.location_text != *b.location_text) {
        return false;
    }
    const auto in_gap = [&](double start, double end) { return start < b.start_s - kEps && end > a.end_s + kEps; };
    if (const auto p = ctx.problems.find(a.clip_id); p != ctx.problems.end()) {
        if (std::ranges::any_of(p->second, [&](const auto& r) { return in_gap(r.start_s, r.end_s); })) {
            return false;
        }
    }
    return std::ranges::none_of(plan.sections, [&](const auto& section) {
        return std::ranges::any_of(section.segments, [&](const auto& s) {
            return &s != &a && &s != &b && s.clip_id == a.clip_id && in_gap(s.start_s, s.end_s);
        });
    });
}

void shrink(models::EditPlan& plan, models::PlanSection& section, double excess, const PlanContext& ctx) {
    const double min_len = ctx.format->min_segment_s;
    std::vector<models::Segment*> order;
    order.reserve(section.segments.size());
    for (auto& s : section.segments) {
        if (s.kind == models::SegmentKind::Clip) {
            order.push_back(&s);
        }
    }
    std::ranges::sort(order, [](const auto* a, const auto* b) { return segment_duration(*a) > segment_duration(*b); });
    for (auto* seg : order) {
        if (excess <= kEps) {
            break;
        }
        const double room = segment_duration(*seg) - min_len;
        if (room <= kEps) {
            continue;
        }
        const double wanted = seg->end_s - std::min(excess, room);
        const double end = cut_point(ctx, seg->clip_id, wanted, -1);
        if (end - seg->start_s >= min_len - kEps && end < seg->end_s) {
            excess -= seg->end_s - end;
            seg->end_s = end;
        }
    }
    (void)plan;
}

void grow(models::EditPlan& plan, models::PlanSection& section, double need, const PlanContext& ctx) {
    for (auto& seg : section.segments) {  // later ends first
        if (need <= kEps) {
            return;
        }
        if (seg.kind != models::SegmentKind::Clip) {
            continue;
        }
        const double limit = std::min(clip_duration(ctx, seg.clip_id), next_use(plan, seg));
        const double wanted = std::min(limit, seg.end_s + need);
        double end = cut_point(ctx, seg.clip_id, wanted, -1);
        if (end > limit) {
            end = limit;
        }
        if (end > seg.end_s + kEps && sentence_at(ctx, seg.clip_id, end) == nullptr) {
            need -= end - seg.end_s;
            seg.end_s = end;
        }
    }
    for (auto& seg : section.segments) {  // then earlier starts
        if (need <= kEps) {
            return;
        }
        if (seg.kind != models::SegmentKind::Clip) {
            continue;
        }
        const double limit = previous_use(plan, seg);
        const double wanted = std::max(limit, seg.start_s - need);
        double start = cut_point(ctx, seg.clip_id, wanted, +1);
        if (start < limit) {
            start = limit;
        }
        if (start < seg.start_s - kEps && sentence_at(ctx, seg.clip_id, start) == nullptr) {
            need -= seg.start_s - start;
            seg.start_s = start;
        }
    }
}

}  // namespace

PlanContext make_plan_context(const VideoFormat& format, double target_s, const models::ClipList& clips,
                              const models::Transcript* transcript, const models::SceneList* scenes,
                              std::vector<std::string> places) {
    PlanContext ctx;
    ctx.format = &format;
    ctx.target_s = target_s;
    for (const auto& c : clips.clips) {
        ctx.clips[c.id] = c;
    }
    if (transcript != nullptr) {
        for (const auto& clip : transcript->clips) {
            auto& ranges = ctx.speech[clip.clip_id];
            for (const auto& s : clip.segments) {
                TimeRange r{s.start_s, s.end_s};
                if (!s.words.empty()) {
                    r = {s.words.front().start_s, s.words.back().end_s};
                }
                if (r.end_s > r.start_s) {
                    ranges.push_back(r);
                }
            }
        }
    }
    if (scenes != nullptr) {
        for (const auto& scene : scenes->scenes) {
            std::string label;
            for (const auto& issue : scene.issues) {
                if (issue.severity == models::IssueSeverity::Major) {
                    label += (label.empty() ? "" : ", ") + nlohmann::json(issue.type).get<std::string>();
                }
            }
            if (!label.empty()) {
                ctx.problems[scene.clip_id].push_back({scene.start_s, scene.end_s, label});
            }
        }
    }
    ctx.places = std::move(places);
    return ctx;
}

double segment_duration(const models::Segment& s) {
    return std::max(0.0, s.end_s - s.start_s);
}

double section_duration(const models::PlanSection& s) {
    double total = 0.0;
    for (const auto& seg : s.segments) {
        total += segment_duration(seg);
    }
    return total;
}

double plan_duration(const models::EditPlan& plan) {
    double total = 0.0;
    for (const auto& s : plan.sections) {
        total += section_duration(s);
    }
    return total;
}

std::map<std::string, double> section_targets(const PlanContext& ctx, const models::EditPlan& plan) {
    std::map<std::string, double> targets;
    double shares = 0.0;
    for (const auto& s : plan.sections) {
        if (const auto* f = ctx.format->section(s.id); f != nullptr && !s.segments.empty()) {
            targets[s.id] = f->share;
            shares += f->share;
        }
    }
    if (shares <= 0.0) {
        return targets;
    }
    for (auto& [id, t] : targets) {
        t = t / shares * ctx.target_s;
    }
    // The end screen covers the last seconds: the last section must be at least that long.
    const std::string& last = plan.sections.back().id;
    if (targets.contains(last) && targets[last] < ctx.format->end_screen_s && targets.size() > 1) {
        const double others = ctx.target_s - targets[last];
        const double remaining = ctx.target_s - ctx.format->end_screen_s;
        for (auto& [id, t] : targets) {
            t = id == last ? ctx.format->end_screen_s : t * std::max(0.0, remaining) / others;
        }
    }
    return targets;
}

double cut_point(const PlanContext& ctx, const std::string& clip_id, double t, int direction) {
    for (int step = 0; step < kMaxSnapSteps; ++step) {
        const auto* sentence = sentence_at(ctx, clip_id, t);
        if (sentence == nullptr) {
            return t;
        }
        if (direction < 0) {
            t = sentence->start_s;
        } else if (direction > 0) {
            t = sentence->end_s;
        } else {
            t = (t - sentence->start_s <= sentence->end_s - t) ? sentence->start_s : sentence->end_s;
        }
    }
    return t;
}

int join_jump_cuts(models::EditPlan& plan, const PlanContext& ctx) {
    int joined = 0;
    for (auto& section : plan.sections) {
        auto& segments = section.segments;
        for (std::size_t i = 0; i + 1 < segments.size();) {
            if (!can_join(plan, ctx, segments[i], segments[i + 1])) {
                ++i;
                continue;
            }
            segments[i].end_s = segments[i + 1].end_s;
            if (!segments[i].location_text) {
                segments[i].location_text = segments[i + 1].location_text;
            }
            segments.erase(segments.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            ++joined;
        }
    }
    return joined;
}

void tidy_plan(models::EditPlan& plan, const PlanContext& ctx) {
    const double min_len = ctx.format->min_segment_s;
    for (auto& section : plan.sections) {
        for (auto& seg : section.segments) {
            if (seg.kind != models::SegmentKind::Clip || !ctx.clips.contains(seg.clip_id)) {
                continue;
            }
            const double duration = clip_duration(ctx, seg.clip_id);
            seg.start_s = std::clamp(seg.start_s, 0.0, duration);
            seg.end_s = std::clamp(seg.end_s, 0.0, duration);
            double start = cut_point(ctx, seg.clip_id, seg.start_s, 0);
            if (seg.end_s - start < min_len) {
                start = cut_point(ctx, seg.clip_id, seg.start_s, -1);
            }
            double end = cut_point(ctx, seg.clip_id, seg.end_s, 0);
            if (end - start < min_len) {
                end = std::min(duration, cut_point(ctx, seg.clip_id, seg.end_s, +1));
            }
            seg.start_s = start;
            seg.end_s = end;
        }
    }
    if (plan.sections.empty()) {
        return;
    }
    const auto targets = section_targets(ctx, plan);
    for (auto& section : plan.sections) {
        const auto it = targets.find(section.id);
        if (it == targets.end()) {
            continue;
        }
        const double target = it->second;
        const double actual = section_duration(section);
        const double band = kSectionTolerance * kAimTolerance * target;
        if (actual > target + band) {
            shrink(plan, section, actual - target, ctx);
        } else if (actual < target - band) {
            grow(plan, section, target - actual, ctx);
        }
    }
}

std::vector<PlanIssue> validate_plan(const models::EditPlan& plan, const PlanContext& ctx) {
    std::vector<PlanIssue> issues;
    const auto error = [&](std::string section, int segment, std::string message) {
        issues.push_back(PlanIssue{IssueLevel::Error, std::move(section), segment, std::move(message)});
    };
    const auto warning = [&](std::string section, int segment, std::string message) {
        issues.push_back(PlanIssue{IssueLevel::Warning, std::move(section), segment, std::move(message)});
    };
    const auto& format = *ctx.format;
    if (plan.sections.empty()) {
        error("", -1, "Rencana tidak punya bagian sama sekali.");
        return issues;
    }

    // ---- sections: known, in format order, required ones filled
    std::set<std::string> seen;
    int last_index = -1;
    for (const auto& section : plan.sections) {
        const auto it = std::ranges::find_if(format.sections, [&](const auto& f) { return f.id == section.id; });
        if (it == format.sections.end()) {
            std::string known;
            for (const auto& f : format.sections) {
                known += (known.empty() ? "" : ", ") + f.id;
            }
            error(section.id, -1,
                  "Bagian \"" + section.id + "\" tidak ada di format " + format.id + " (pilihan: " + known + ").");
            continue;
        }
        if (!seen.insert(section.id).second) {
            error(section.id, -1, "Bagian \"" + section.id + "\" muncul lebih dari sekali; gabungkan segmennya.");
            continue;
        }
        const int index = static_cast<int>(it - format.sections.begin());
        if (index < last_index) {
            error(section.id, -1,
                  "Bagian \"" + section.id +
                      "\" harus berada sebelum bagian sebelumnya; ikuti urutan "
                      "bagian di format " +
                      format.id + ".");
        }
        last_index = std::max(last_index, index);
        if (!section.music_mood.empty() &&
            std::ranges::find(format.music_moods, section.music_mood) == format.music_moods.end()) {
            error(section.id, -1,
                  "Mood musik \"" + section.music_mood + "\" di bagian \"" + section.id + "\" tidak dikenal.");
        }
    }
    for (const auto& f : format.sections) {
        if (f.optional) {
            continue;
        }
        const auto it = std::ranges::find_if(plan.sections, [&](const auto& s) { return s.id == f.id; });
        if (it == plan.sections.end() || it->segments.empty()) {
            error(f.id, -1, "Bagian wajib \"" + f.id + "\" (" + f.title + ") belum berisi segmen.");
        }
    }

    // ---- segments
    std::set<std::string> ids;
    struct Use {
        const models::Segment* seg;
        std::string where;
    };
    std::map<std::string, std::vector<Use>> uses;
    for (const auto& section : plan.sections) {
        for (std::size_t i = 0; i < section.segments.size(); ++i) {
            const auto& seg = section.segments[i];
            const int n = static_cast<int>(i);
            const std::string where = segment_label(section, i);
            if (!seg.id.empty() && !ids.insert(seg.id).second) {
                error(section.id, n, where + ": id segmen \"" + seg.id + "\" dipakai dua kali.");
            }
            const bool narration = seg.kind == models::SegmentKind::Narration;
            if (narration) {
                const auto take = seg.narration_id ? ctx.narrations.find(*seg.narration_id) : ctx.narrations.end();
                if (take == ctx.narrations.end()) {
                    error(section.id, n,
                          where + ": rekaman narasi \"" + seg.narration_id.value_or("") +
                              "\" tidak ada di narration.json; rekam ulang atau hapus segmen ini.");
                    continue;
                }
                if (std::abs(segment_duration(seg) - take->second) > kNarrationTolerance) {
                    error(section.id, n,
                          where + ": gambar " + seconds(segment_duration(seg)) + " dtk, narasinya " +
                              seconds(take->second) + " dtk; tempatkan ulang narasinya.");
                }
            }
            const auto clip = ctx.clips.find(seg.clip_id);
            if (clip == ctx.clips.end()) {
                error(section.id, n, where + ": klip \"" + seg.clip_id + "\" tidak ada di clips.json.");
                continue;
            }
            const double duration = clip->second.duration_s;
            if (seg.start_s < 0.0 || seg.end_s > duration + kCutTolerance) {
                error(section.id, n, where + ": di luar durasi klip (0–" + seconds(duration) + " dtk).");
            }
            if (seg.end_s <= seg.start_s) {
                error(section.id, n, where + ": waktu selesai harus setelah waktu mulai.");
                continue;
            }
            if (segment_duration(seg) < format.min_segment_s - kEps) {
                error(
                    section.id, n,
                    where + ": lebih pendek dari " + seconds(format.min_segment_s) + " detik; perpanjang atau hapus.");
            }
            for (const double t : {seg.start_s, seg.end_s}) {
                if (narration) {
                    break;  // the clip's own sound is turned down under a voiceover
                }
                if (const auto* s = sentence_at(ctx, seg.clip_id, t)) {
                    error(section.id, n,
                          where + ": memotong kalimat di detik " + seconds(t) + " (kalimat " + seconds(s->start_s) +
                              "–" + seconds(s->end_s) + " dtk); geser ke awal atau akhir kalimat.");
                }
            }
            if (seg.location_text) {
                const auto text = lower(*seg.location_text);
                const bool known =
                    std::ranges::any_of(ctx.places, [&](const std::string& p) { return lower(p) == text; });
                if (!known) {
                    error(section.id, n,
                          where + ": teks lokasi \"" + *seg.location_text +
                              "\" tidak ada di catatan (kamus istilah, bagian places). Hapus atau "
                              "tambahkan ke kamus.");
                }
            }
            if (const auto p = ctx.problems.find(seg.clip_id); p != ctx.problems.end()) {
                for (const auto& r : p->second) {
                    if (seg.start_s < r.end_s && seg.end_s > r.start_s) {
                        warning(section.id, n, where + ": memakai footage bermasalah (" + r.label + ").");
                        break;
                    }
                }
            }
            if (i > 0 && !format.portrait() && is_jump_cut(section.segments[i - 1], seg)) {
                warning(section.id, n,
                        where +
                            ": gambar akan melompat, karena segmen sebelumnya dari klip yang sama dan waktunya "
                            "berdekatan; gabungkan keduanya atau selipkan klip lain di antaranya.");
            }
            uses[seg.clip_id].push_back({&seg, where});
        }
    }
    for (auto& [clip, list] : uses) {
        std::ranges::sort(list, [](const Use& a, const Use& b) { return a.seg->start_s < b.seg->start_s; });
        for (std::size_t i = 1; i < list.size(); ++i) {
            const double overlap = std::min(list[i - 1].seg->end_s, list[i].seg->end_s) - list[i].seg->start_s;
            if (overlap > kOverlapTolerance) {
                error("", -1, list[i].where + ": footage yang sama sudah dipakai di " + list[i - 1].where + ".");
            }
        }
    }

    // ---- durations
    const double total = plan_duration(plan);
    if (std::abs(total - ctx.target_s) > kTotalTolerance * ctx.target_s) {
        error("", -1,
              "Total durasi " + seconds(total) + " dtk; harus " + seconds(ctx.target_s * (1 - kTotalTolerance)) + "–" +
                  seconds(ctx.target_s * (1 + kTotalTolerance)) + " dtk (target " + seconds(ctx.target_s) +
                  " dtk ±15%).");
    }
    if (ctx.format->max_duration_s && total > *ctx.format->max_duration_s + kEps) {
        error("", -1,
              "Total durasi " + seconds(total) + " dtk melebihi batas format " + ctx.format->name + " (" +
                  seconds(*ctx.format->max_duration_s) + " dtk).");
    }
    for (const auto& [id, target] : section_targets(ctx, plan)) {
        const auto it = std::ranges::find_if(plan.sections, [&](const auto& s) { return s.id == id; });
        const double actual = section_duration(*it);
        if (std::abs(actual - target) > kSectionTolerance * target + kEps) {
            error(id, -1,
                  "Bagian \"" + id + "\" berdurasi " + seconds(actual) + " dtk; harus " +
                      seconds(target * (1 - kSectionTolerance)) + "–" + seconds(target * (1 + kSectionTolerance)) +
                      " dtk.");
        }
    }
    const auto& last = plan.sections.back();
    if (last.id != format.sections.back().id) {
        error(last.id, -1,
              "Bagian terakhir harus \"" + format.sections.back().id + "\" (" + format.sections.back().title +
                  "), karena " + seconds(format.end_screen_s) + " detik terakhir tertutup end screen.");
    } else if (section_duration(last) < format.end_screen_s - kEps) {
        error(last.id, -1,
              "Bagian terakhir \"" + last.id + "\" harus minimal " + seconds(format.end_screen_s) +
                  " detik untuk end screen.");
    }
    return issues;
}

bool has_errors(const std::vector<PlanIssue>& issues) {
    return std::ranges::any_of(issues, [](const PlanIssue& i) { return i.level == IssueLevel::Error; });
}

std::string describe_issues(const std::vector<PlanIssue>& issues, std::size_t limit) {
    std::string out;
    std::size_t shown = 0;
    for (const auto level : {IssueLevel::Error, IssueLevel::Warning}) {
        for (const auto& i : issues) {
            if (i.level != level) {
                continue;
            }
            if (shown == limit) {
                return out + "... dan " + std::to_string(issues.size() - shown) + " masalah lain\n";
            }
            out += std::string(level == IssueLevel::Error ? "- " : "- (peringatan) ") + i.message + "\n";
            ++shown;
        }
    }
    return out;
}

}  // namespace tc
