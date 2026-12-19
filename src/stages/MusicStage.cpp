#include "stages/MusicStage.hpp"

#include <format>

#include "core/Document.hpp"
#include "core/Hash.hpp"
#include "core/MusicCatalog.hpp"
#include "core/MusicPicker.hpp"
#include "core/TimeUtil.hpp"
#include "core/Timeline.hpp"

namespace fs = std::filesystem;

namespace tc {

std::string plan_fingerprint(const models::EditPlan& plan) {
    nlohmann::json j = plan;
    j.erase("generated_by");  // who made it does not change the video
    return fingerprint(j.dump());
}

fs::path track_path(const Paths& paths, const models::MusicTrack& track) {
    const fs::path file(track.file);
    return file.is_absolute() ? file : paths.music_library_dir() / file;
}

Result<PlanCheck> load_valid_plan(const Paths& paths, const PlanInputs& inputs) {
    auto check = check_plan_file(paths, inputs);
    if (!check) {
        if (check.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound, "Rencana edit " + inputs.plan_file(paths).filename().string() +
                                                       " belum ada. Buat dulu dengan: travelcut run " +
                                                       inputs.project.id + " --to plan");
        }
        return tl::unexpected(check.error());
    }
    if (has_errors(check->issues)) {
        return make_error(ErrorCode::Validation,
                          "Rencana edit belum valid. Perbaiki dengan: travelcut plan-edit " + inputs.project.id,
                          describe_issues(check->issues));
    }
    return check;
}

bool MusicStage::is_complete(const StageContext& ctx) const {
    auto inputs = load_plan_inputs(ctx.paths, ctx.project, format_);
    if (!inputs) {
        return false;
    }
    auto plan = check_plan_file(ctx.paths, *inputs);
    auto music = load_document<models::MusicPlan>(
        inputs->output_file(ctx.paths, models::DocumentTraits<models::MusicPlan>::file_name));
    return plan && music && music->format == inputs->output && music->plan_hash == plan_fingerprint(plan->plan);
}

Result<void> MusicStage::run(StageContext& ctx) {
    auto inputs = load_plan_inputs(ctx.paths, ctx.project, format_);
    if (!inputs) {
        return tl::unexpected(inputs.error());
    }
    auto check = load_valid_plan(ctx.paths, *inputs);
    if (!check) {
        return tl::unexpected(check.error());
    }
    const auto& plan = check->plan;

    auto loaded_library = load_music_library(ctx.paths);
    if (!loaded_library) {
        return tl::unexpected(loaded_library.error());
    }
    auto library = std::move(*loaded_library);
    models::MusicHistory history;
    if (auto loaded = load_document<models::MusicHistory>(ctx.paths.music_history_file())) {
        history = std::move(*loaded);
    }

    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    std::set<std::string> available;
    int unlicensed = 0;
    for (auto& track : library.tracks) {
        const auto file = track_path(ctx.paths, track);
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            ctx.log.warn("File lagu {} tidak ditemukan: {}", track.id, file.string());
            continue;
        }
        if (const auto license = check_license(ctx.paths, track); !license.complete()) {
            ctx.log.info("Lagu {} belum dipakai: lisensi belum lengkap ({})", track.id, license.missing.front());
            ++unlicensed;
            continue;
        }
        if (track.duration_s <= 0.0) {
            if (auto info = ffmpeg.probe(file, ctx.stop)) {
                track.duration_s = info->duration_s;
            }
        }
        available.insert(track.id);
    }

    const auto timeline = make_timeline(plan, ctx.config.render.transition_s);
    MusicRequest request;
    request.project = ctx.project;
    request.format = inputs->output;
    for (std::size_t i = 0; i < plan.sections.size(); ++i) {
        request.sections.emplace_back(plan.sections[i].id, plan.sections[i].music_mood);
        request.durations.push_back(timeline.sections[i].end_s - timeline.sections[i].start_s);
    }
    for (const auto& section : plan.sections) {
        request.story_parts.push_back(story_part_of(ctx.config.music, section.id));
    }
    auto choice = pick_music(request, library, history, available);
    if (unlicensed > 0) {
        choice.warnings.push_back(std::format(
            "{} lagu di Bank Musik belum dipakai karena data lisensinya belum lengkap; lengkapi di halaman Bank Musik.",
            unlicensed));
    }
    choice.plan.plan_hash = plan_fingerprint(plan);
    choice.plan.warnings = choice.warnings;
    for (const auto& w : choice.warnings) {
        ctx.log.warn("{}", w);
    }
    const auto music_file = inputs->output_file(ctx.paths, models::DocumentTraits<models::MusicPlan>::file_name);
    if (auto saved = save_document(music_file, choice.plan); !saved) {
        return tl::unexpected(saved.error());
    }
    record_use(history, choice.plan, ctx.project, now_iso8601_utc());
    if (auto saved = save_document(ctx.paths.music_history_file(), history); !saved) {
        return tl::unexpected(saved.error());
    }
    std::set<std::string> songs;
    for (const auto& c : choice.plan.cues) {
        songs.insert(c.track_id);
    }
    ctx.report(name(), 100.0,
               songs.empty() ? std::string("Tanpa musik")  // NOLINT(readability-magic-numbers)
                             : std::format("{} lagu untuk {} bagian", songs.size(), choice.plan.cues.size()));
    return {};
}

}  // namespace tc
