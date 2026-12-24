#include "stages/ShortsPlanStage.hpp"

#include <filesystem>
#include <format>

#include "core/Document.hpp"
#include "core/ShortsPlanner.hpp"
#include "core/StoryInput.hpp"
#include "stages/PlanStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kFull = 100.0;

std::string output_id(const std::string& format, int n) {
    return std::format("{}-{}", format, n);
}

std::string join(const std::vector<std::string>& items, std::string_view sep) {
    std::string out;
    for (const auto& i : items) {
        out += (out.empty() ? "" : std::string(sep)) + i;
    }
    return out;
}

std::string theme_text(models::Theme theme) {
    switch (theme) {
    case models::Theme::Beach:
        return "pantai";
    case models::Theme::Mountain:
        return "pegunungan";
    default:
        return "liburan keluarga";
    }
}

struct Built {
    models::EditPlan plan;
    std::vector<PlanIssue> issues;
};

Built build(const ShortPick& pick, const std::vector<Moment>& moments, const PlanInputs& in, const std::string& output,
            double target) {
    Built b;
    b.plan = build_short_plan(pick, moments, in.format, output, target);
    const auto ctx = in.context(target);
    tidy_plan(b.plan, ctx);
    b.issues = validate_plan(b.plan, ctx);
    return b;
}

}  // namespace

bool ShortsPlanStage::is_complete(const StageContext& ctx) const {
    auto first = load_plan_inputs(ctx.paths, ctx.project, output_id(format_, 1));
    if (!first) {
        return false;
    }
    for (int n = 1; n <= first->format.outputs; ++n) {
        auto in = load_plan_inputs(ctx.paths, ctx.project, output_id(format_, n));
        if (!in) {
            return false;
        }
        auto check = check_plan_file(ctx.paths, *in);
        if (!check || has_errors(check->issues)) {
            return false;
        }
    }
    return true;
}

Result<void> ShortsPlanStage::run(StageContext& ctx) {
    auto loaded = load_plan_inputs(ctx.paths, ctx.project, output_id(format_, 1));
    if (!loaded) {
        return tl::unexpected(loaded.error());
    }
    const PlanInputs& in = *loaded;
    const int count = in.format.outputs;
    const double target = in.target_s();
    const auto summaries = load_document<models::ClipSummaryList>(
        ctx.paths.project_file(ctx.project, models::DocumentTraits<models::ClipSummaryList>::file_name));
    const auto moments =
        build_moments(in.clips, in.scenes ? &*in.scenes : nullptr, in.transcript ? &*in.transcript : nullptr,
                      summaries ? &*summaries : nullptr, kMaxShortMoments);
    if (moments.empty()) {
        return make_error(ErrorCode::Validation,
                          "Belum ada momen yang bisa dipakai untuk Shorts. Jalankan dulu: "
                          "travelcut run " +
                              ctx.project + " --to analyze");
    }
    ctx.log.info("Shorts {}: {} video, target {:.0f} dtk, {} momen", in.format.id, count, target, moments.size());

    std::vector<ShortPick> ai;
    std::optional<models::GeneratedBy> generated_by;
    if (use_ai_) {
        ctx.report(name(), 0.0, "Memilih momen untuk Shorts");
        auto style = load_style(ctx.paths.style_file());
        std::map<std::string, std::string> values = {
            {"tone", style ? style->tone : std::string("hangat, santai")},
            {"count", std::to_string(count)},
            {"target", std::format("{:.0f}", target)},
            {"places", in.places.empty() ? std::string("(tidak ada)") : join(in.places, ", ")},
            {"moods", join(in.format.music_moods, ", ")},
            {"rules",
             in.format.editing_rules.empty() ? std::string("(tidak ada)") : join(in.format.editing_rules, " ")},
            {"theme", theme_text(in.project.theme)},
            {"sections", sections_text(in.format, target)},
            {"moments", short_moments_text(moments)},
            {"feedback", ""}};
        std::string failure;
        std::string feedback;  // problems of the previous answer
        auto provider = llm_(kShortsTask);
        if (!provider) {
            failure = provider.error().message;
        }
        for (int attempt = 0; provider && attempt <= kMaxPlanRepairs; ++attempt) {
            if (ctx.stop.stop_requested()) {
                return make_error(ErrorCode::Cancelled, "Perencanaan Shorts dibatalkan.");
            }
            auto request = build_llm_request(kShortsTask, "shorts_plan", values);
            if (!request) {
                return tl::unexpected(request.error());
            }
            request->scope = format_;
            request->problems = feedback;
            auto answer = request_json(**provider, *request, ctx.stop);
            if (!answer) {
                if (answer.error().code == ErrorCode::Cancelled) {
                    return tl::unexpected(answer.error());
                }
                failure = answer.error().message;
                break;
            }
            auto picks = picks_from_answer(answer->value);
            const auto problems = check_short_picks(picks, moments, in.format, count);
            ctx.log.info("Shorts AI percobaan {}: {} Shorts, {} masalah", attempt + 1, picks.size(), problems.size());
            if (problems.empty()) {
                ai = std::move(picks);
                generated_by = answer->generated_by;
                failure.clear();
                break;
            }
            failure = std::format("jawabannya masih punya {} masalah", problems.size());
            feedback = "- " + join(problems, "\n- ") + "\n";
            values["feedback"] = "\nJawaban sebelumnya (JSON):\n" + answer->value.dump() +
                                 "\n\nMasalah yang harus diperbaiki:\n" + feedback +
                                 "Kirim ulang SEMUA Shorts tanpa masalah di atas.";
        }
        if (!failure.empty()) {
            ctx.log.warn("AI tidak dipakai untuk Shorts ({}); momen dipilih otomatis tanpa AI.", failure);
        }
    }

    const auto rules = pick_shorts(moments, in.format, target, count, in.project.theme);
    for (int n = 1; n <= count; ++n) {
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Perencanaan Shorts dibatalkan.");
        }
        const auto output = output_id(format_, n);
        ctx.report(name(), kFull * (n - 1) / count, std::format("Menyusun Short {}/{}", n, count));
        auto out_in = load_plan_inputs(ctx.paths, ctx.project, output);
        if (!out_in) {
            return tl::unexpected(out_in.error());
        }
        if (!ctx.fresh) {  // keep a Short that is already valid (maybe edited by hand)
            if (auto check = check_plan_file(ctx.paths, *out_in); check && !has_errors(check->issues)) {
                continue;
            }
        }
        const auto index = static_cast<std::size_t>(n - 1);
        Built chosen;
        bool from_ai = false;
        if (index < ai.size()) {
            chosen = build(ai[index], moments, in, output, target);
            from_ai = !has_errors(chosen.issues);
            if (!from_ai) {
                ctx.log.warn("Short {} dari AI belum valid, dipakai pilihan otomatis:\n{}", n,
                             describe_issues(chosen.issues));
            }
        }
        if (!from_ai && index < rules.size()) {
            chosen = build(rules[index], moments, in, output, target);
        }
        if (from_ai) {
            chosen.plan.generated_by = generated_by;
        }
        if (auto saved = save_document(out_in->plan_file(ctx.paths), chosen.plan); !saved) {
            return tl::unexpected(saved.error());
        }
        if (has_errors(chosen.issues)) {
            return make_error(ErrorCode::Validation,
                              std::format("Short {} belum valid: footage yang cocok belum cukup. Rencana disimpan di "
                                          "{}; perbaiki dengan travelcut plan-edit {} --format {}, atau kurangi "
                                          "jumlah Shorts di format shorts.",
                                          n, out_in->plan_file(ctx.paths).filename().string(), ctx.project, output),
                              describe_issues(chosen.issues));
        }
        if (const auto ai_file = out_in->plan_file(ctx.paths, true); from_ai && !fs::exists(ai_file)) {
            if (auto saved = save_document(ai_file, chosen.plan); !saved) {
                return tl::unexpected(saved.error());
            }
        }
    }
    ctx.report(name(), kFull, std::format("{} Shorts siap", count));
    return {};
}

}  // namespace tc
