#include "stages/PlanStage.hpp"

#include <format>
#include <limits>

#include "core/Document.hpp"
#include "core/Glossary.hpp"
#include "core/ProjectStore.hpp"
#include "core/Schema.hpp"
#include "core/StoryInput.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kMapShare = 60.0;
constexpr double kFull = 100.0;

template <class T>
fs::path file_of(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<T>::file_name);
}

std::string theme_name(models::Theme theme) {
    return nlohmann::json(theme).get<std::string>();
}

std::string join(const std::vector<std::string>& items, std::string_view separator) {
    std::string out;
    for (const auto& i : items) {
        out += (out.empty() ? "" : std::string(separator)) + i;
    }
    return out;
}

std::string scene_lines(const models::SceneList* scenes, const std::string& clip_id) {
    std::string out;
    if (scenes != nullptr) {
        for (const auto& s : scenes->scenes) {
            if (s.clip_id != clip_id) {
                continue;
            }
            std::string issues;
            for (const auto& i : s.issues) {
                issues += (issues.empty() ? "" : ", ") + nlohmann::json(i.type).get<std::string>();
            }
            std::string category = "-";
            if (const auto& c = s.category; c.has_value()) {
                const nlohmann::json name = *c;
                category = name.get<std::string>();
            }
            out += std::format("[{:.1f}–{:.1f}] {}: {}{}\n", s.start_s, s.end_s, category,
                               s.description.empty() ? "(tanpa deskripsi)" : s.description,
                               issues.empty() ? "" : " (masalah: " + issues + ")");
        }
    }
    return out.empty() ? "(belum dianalisis)\n" : out;
}

Result<models::ClipSummary> summarize(ILlmProvider& provider, const PlanInputs& in, const models::Clip& clip,
                                      std::optional<models::GeneratedBy>& generated_by, const std::stop_token& stop) {
    std::vector<std::string> section_ids;
    section_ids.reserve(in.format.sections.size());
    for (const auto& s : in.format.sections) {
        section_ids.push_back(s.id);
    }
    auto speech = speech_lines(in.transcript ? &*in.transcript : nullptr, clip.id);
    if (speech.size() > kMaxSpeechLinesChars) {
        speech = speech.substr(0, kMaxSpeechLinesChars) + "...\n";
    }
    auto request = build_llm_request(
        kSummaryTask, "summarize_clip",
        {{"theme", theme_name(in.project.theme)},
         {"sections", join(section_ids, ", ")},
         {"clip_id", clip.id},
         {"duration", std::format("{:.1f}", clip.duration_s)},
         {"recorded_at", clip.recorded_at_corrected.value_or(clip.recorded_at.value_or("tidak diketahui"))},
         {"device", clip.device},
         {"scenes", scene_lines(in.scenes ? &*in.scenes : nullptr, clip.id)},
         {"speech", speech}});
    if (!request) {
        return tl::unexpected(request.error());
    }
    auto answer = request_json(provider, *request, stop);
    if (!answer) {
        return tl::unexpected(answer.error());
    }
    generated_by = answer->generated_by;
    models::ClipSummary summary;
    summary.clip_id = clip.id;
    summary.summary = answer->value.at("summary").get<std::string>();
    summary.suggested_section = answer->value.at("suggested_section").get<std::string>();
    for (const auto& h : answer->value.at("highlights")) {
        summary.highlights.push_back(
            {h.at("start_s").get<double>(), h.at("end_s").get<double>(), h.at("why").get<std::string>()});
    }
    return summary;
}

std::string rules_text(const VideoFormat& format) {
    if (format.editing_rules.empty()) {
        return "(tidak ada)";
    }
    std::string out;
    for (const auto& r : format.editing_rules) {
        out += "\n- " + r;
    }
    return out;
}

std::size_t error_count(const std::vector<PlanIssue>& issues) {
    return static_cast<std::size_t>(
        std::ranges::count_if(issues, [](const PlanIssue& i) { return i.level == IssueLevel::Error; }));
}

}  // namespace

PlanContext PlanInputs::context(double target) const {
    auto ctx = make_plan_context(format, target, clips, transcript ? &*transcript : nullptr,
                                 scenes ? &*scenes : nullptr, places);
    if (narration) {
        for (const auto& take : narration->takes) {
            ctx.narrations[take.id] = take.duration_s;
        }
    }
    return ctx;
}

double PlanInputs::target_s() const {
    return effective_target_s(format, usable_footage_s(clips, scenes ? &*scenes : nullptr));
}

fs::path PlanInputs::plan_file(const Paths& paths, bool ai_snapshot) const {
    return paths.project_file(project.id, models::edit_plan_file(output, ai_snapshot));
}

fs::path PlanInputs::output_file(const Paths& paths, std::string_view file_name) const {
    return paths.project_file(project.id, models::output_file_name(file_name, output, project.format));
}

Result<PlanInputs> load_plan_inputs(const Paths& paths, const std::string& project, const std::string& format_id) {
    PlanInputs in;
    auto p = load_project(paths, project);
    if (!p) {
        return tl::unexpected(p.error());
    }
    in.project = std::move(*p);
    in.output = format_id.empty() ? in.project.format : format_id;
    auto format = load_format(paths, in.output);
    if (!format) {
        return tl::unexpected(format.error());
    }
    in.format = std::move(*format);
    auto clips = load_document<models::ClipList>(file_of<models::ClipList>(paths, project));
    if (!clips) {
        if (clips.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound,
                              "clips.json belum ada. Jalankan tahap sebelumnya dulu: travelcut run " + project);
        }
        return tl::unexpected(clips.error());
    }
    in.clips = std::move(*clips);
    if (in.clips.clips.empty()) {
        return make_error(ErrorCode::Validation, "Proyek " + project + " belum punya klip yang bisa dipakai.");
    }
    if (auto t = load_document<models::Transcript>(file_of<models::Transcript>(paths, project))) {
        in.transcript = std::move(*t);
    }
    if (auto s = load_document<models::SceneList>(file_of<models::SceneList>(paths, project))) {
        in.scenes = std::move(*s);
    }
    if (auto n = load_document<models::NarrationList>(file_of<models::NarrationList>(paths, project))) {
        in.narration = std::move(*n);
    }
    auto glossary = load_glossary(paths.glossary_file());
    if (!glossary) {
        return tl::unexpected(glossary.error());
    }
    in.places = glossary->places;
    return in;
}

Result<PlanCheck> check_plan_file(const Paths& paths, const PlanInputs& inputs) {
    const auto file = inputs.plan_file(paths);
    auto plan = load_document<models::EditPlan>(file);
    if (!plan) {
        return tl::unexpected(plan.error());
    }
    const double target = plan->target_duration_s > 0.0 ? plan->target_duration_s : inputs.target_s();
    const auto ctx = inputs.context(target);
    auto issues = validate_plan(*plan, ctx);
    return PlanCheck{std::move(*plan), std::move(issues)};
}

bool PlanStage::is_complete(const StageContext& ctx) const {
    auto inputs = load_plan_inputs(ctx.paths, ctx.project, output_);
    if (!inputs) {
        return false;
    }
    auto check = check_plan_file(ctx.paths, *inputs);
    return check && !has_errors(check->issues);
}

Result<void> PlanStage::run(StageContext& ctx) {
    auto loaded = load_plan_inputs(ctx.paths, ctx.project, output_);
    if (!loaded) {
        return tl::unexpected(loaded.error());
    }
    const PlanInputs& in = *loaded;
    const auto summaries_file = file_of<models::ClipSummaryList>(ctx.paths, ctx.project);

    // ---- map: one summary per clip. Shared by every output of the project: the summaries
    // describe the footage, so a second format (e.g. sinematik) reuses them.
    models::ClipSummaryList summaries;
    summaries.format = in.format.id;
    if (auto existing = load_document<models::ClipSummaryList>(summaries_file);
        existing && (!ctx.fresh || !in.main_output())) {
        summaries = std::move(*existing);  // resume
    }
    std::erase_if(summaries.clips, [&](const models::ClipSummary& s) {
        return std::ranges::none_of(in.clips.clips, [&](const auto& c) { return c.id == s.clip_id; });
    });
    std::unique_ptr<ILlmProvider> summarizer;
    for (std::size_t i = 0; i < in.clips.clips.size(); ++i) {
        const auto& clip = in.clips.clips[i];
        if (std::ranges::any_of(summaries.clips, [&](const auto& s) { return s.clip_id == clip.id; })) {
            continue;
        }
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Perencanaan dibatalkan.");
        }
        ctx.report(name(), kMapShare * static_cast<double>(i) / static_cast<double>(in.clips.clips.size()),
                   std::format("Ringkasan klip {}/{}", i + 1, in.clips.clips.size()));
        if (!summarizer) {
            auto made = llm_(kSummaryTask);
            if (!made) {
                return tl::unexpected(made.error());
            }
            summarizer = std::move(*made);
        }
        auto summary = summarize(*summarizer, in, clip, summaries.generated_by, ctx.stop);
        if (!summary) {
            return tl::unexpected(summary.error());
        }
        summaries.clips.push_back(std::move(*summary));
        if (auto saved = save_document(summaries_file, summaries); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    if (auto saved = save_document(summaries_file, summaries); !saved) {
        return tl::unexpected(saved.error());
    }

    // ---- reduce: story plan, tidy, validate, repair
    const double target = in.target_s();
    const auto plan_ctx = in.context(target);
    const auto moments = build_moments(in.clips, in.scenes ? &*in.scenes : nullptr,
                                       in.transcript ? &*in.transcript : nullptr, &summaries);
    auto style = load_style(ctx.paths.style_file());
    if (!style) {
        return tl::unexpected(style.error());
    }
    std::map<std::string, std::string> values = {
        {"tone", style->tone},
        {"end_screen", std::format("{:.0f}", in.format.end_screen_s)},
        {"min_segment", std::format("{:.1f}", in.format.min_segment_s)},
        {"target", std::format("{:.0f}", target)},
        {"moods", join(in.format.music_moods, ", ")},
        {"places", in.places.empty() ? std::string("(tidak ada)") : join(in.places, ", ")},
        {"format", in.format.name},
        {"theme", theme_name(in.project.theme)},
        {"sections", sections_text(in.format, target)},
        {"summaries", summaries_text(summaries, in.clips)},
        {"moments", moments_text(moments)},
        {"rules", rules_text(in.format)},
        {"feedback", ""}};
    ctx.log.info("Rencana {}: target {:.0f} dtk dari {:.0f} dtk footage layak, {} momen", in.format.id, target,
                 usable_footage_s(in.clips, in.scenes ? &*in.scenes : nullptr), moments.size());

    auto storyteller = llm_(kStoryTask);
    if (!storyteller) {
        return tl::unexpected(storyteller.error());
    }
    std::string problems;  // of the previous answer
    PlanCheck best;
    std::size_t best_errors = std::numeric_limits<std::size_t>::max();
    for (int attempt = 0; attempt <= kMaxPlanRepairs; ++attempt) {
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Perencanaan dibatalkan.");
        }
        ctx.report(name(), kMapShare + (kFull - kMapShare) * attempt / (kMaxPlanRepairs + 1),
                   attempt == 0 ? std::string("Menyusun cerita")
                                : std::format("Memperbaiki rencana ({}/{})", attempt, kMaxPlanRepairs));
        auto request = build_llm_request(kStoryTask, "plan_story", values);
        if (!request) {
            return tl::unexpected(request.error());
        }
        request->scope = in.output;  // paste mode: one package per output
        request->problems = problems;
        auto answer = request_json(**storyteller, *request, ctx.stop);
        if (!answer) {
            return tl::unexpected(answer.error());
        }
        auto draft = plan_from_answer(answer->value, moments, in.format, target);
        draft.plan.format = in.output;
        draft.plan.generated_by = answer->generated_by;
        if (const int joined = join_jump_cuts(draft.plan, plan_ctx); joined > 0) {
            ctx.log.info("{} lompatan di klip yang sama dihilangkan dengan menggabungkan segmennya", joined);
        }
        tidy_plan(draft.plan, plan_ctx);
        auto issues = validate_plan(draft.plan, plan_ctx);
        issues.insert(issues.begin(), draft.issues.begin(), draft.issues.end());
        const std::size_t errors = error_count(issues);
        ctx.log.info("Rencana percobaan {}: {:.0f} dtk, {} masalah", attempt + 1, plan_duration(draft.plan), errors);
        if (errors < best_errors) {
            best = PlanCheck{draft.plan, issues};
            best_errors = errors;
        }
        if (errors == 0) {
            break;
        }
        problems = describe_issues(issues);
        ctx.log.debug("Masalah rencana:\n{}", problems);
        values["feedback"] = "\nRencana sebelumnya (JSON):\n" + answer->value.dump() +
                             "\n\nMasalah yang harus diperbaiki:\n" + problems +
                             "\nKirim ulang rencana LENGKAP yang sudah memperbaiki semua masalah di atas.";
    }

    const auto plan_file = in.plan_file(ctx.paths);
    if (auto saved = save_document(plan_file, best.plan); !saved) {
        return tl::unexpected(saved.error());
    }
    for (const auto& i : best.issues) {
        if (i.level == IssueLevel::Warning) {
            ctx.log.warn("{}", i.message);
        }
    }
    if (has_errors(best.issues)) {
        return make_error(ErrorCode::Validation,
                          std::format("Rencana edit dari AI masih punya {} masalah setelah {} percobaan. Rencana "
                                      "terakhir disimpan di {}. Perbaiki dengan: travelcut plan-edit {}, lalu "
                                      "lanjutkan dengan: travelcut run {}",
                                      error_count(best.issues), kMaxPlanRepairs + 1, plan_file.filename().string(),
                                      ctx.project, ctx.project),
                          describe_issues(best.issues));
    }
    if (const auto ai_file = in.plan_file(ctx.paths, true); !fs::exists(ai_file)) {
        if (auto saved = save_document(ai_file, best.plan); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    ctx.report(name(), kFull, std::format("Rencana {:.0f} dtk siap", plan_duration(best.plan)));
    return {};
}

}  // namespace tc
