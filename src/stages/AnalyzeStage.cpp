#include "stages/AnalyzeStage.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <map>
#include <set>
#include <system_error>

#include "core/Document.hpp"
#include "core/FrameAnalysis.hpp"
#include "core/Keyframes.hpp"
#include "core/ProjectStore.hpp"
#include "core/SceneDetector.hpp"
#include "services/FFmpeg.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kQualityShare = 50.0;  // progress percent for the quality pass when the LLM pass follows
constexpr double kFull = 100.0;

fs::path doc_file(const StageContext& ctx, std::string_view name) {
    return ctx.paths.project_file(ctx.project, std::string(name));
}

template <class T>
fs::path file_of(const StageContext& ctx) {
    return doc_file(ctx, models::DocumentTraits<T>::file_name);
}

std::string theme_name(models::Theme theme) {
    return nlohmann::json(theme).get<std::string>();
}

// clips.json stores the displayed size (rotation already applied), like the proxy.
std::pair<int, int> display_size(const models::Clip& clip) {
    return {clip.width, clip.height};
}

const models::Keyframe* best_keyframe(const models::Scene& scene) {
    const models::Keyframe* best = nullptr;
    for (const auto& k : scene.keyframes) {
        if (!k.blurry && (best == nullptr || k.sharpness > best->sharpness)) {
            best = &k;
        }
    }
    return best;
}

Error with_resume_hint(Error error, const std::string& project) {
    if (!error.message.empty() && error.message.back() != '.') {
        error.message += '.';
    }
    error.message +=
        " Hasil cek kualitas sudah tersimpan; setelah masalahnya beres, lanjutkan dengan: travelcut run " + project;
    return error;
}

}  // namespace

std::string scene_id(const std::string& clip_id, std::size_t index) {
    return std::format("{}-s{:02}", clip_id, index + 1);
}

bool needs_description(const models::Scene& scene) {
    return scene.description.empty() && best_keyframe(scene) != nullptr;
}

std::string speech_in_range(const models::Transcript* transcript, const std::string& clip_id, double start_s,
                            double end_s) {
    if (transcript == nullptr) {
        return {};
    }
    std::string text;
    for (const auto& clip : transcript->clips) {
        if (clip.clip_id != clip_id) {
            continue;
        }
        for (const auto& segment : clip.segments) {
            for (const auto& word : segment.words) {
                const double mid = (word.start_s + word.end_s) / 2.0;
                if (mid < start_s || mid >= end_s) {
                    continue;
                }
                if (text.size() + word.text.size() + 1 > kMaxSpeechChars) {
                    return text;
                }
                if (!text.empty()) {
                    text += ' ';
                }
                text += word.text;
            }
        }
    }
    std::ranges::replace(text, '"', '\'');
    return text;
}

bool AnalyzeStage::is_complete(const StageContext& ctx) const {
    auto clips = load_document<models::ClipList>(file_of<models::ClipList>(ctx));
    auto scenes = load_document<models::SceneList>(file_of<models::SceneList>(ctx));
    if (!clips || !scenes) {
        return false;
    }
    std::set<std::string> analyzed;
    for (const auto& s : scenes->scenes) {
        analyzed.insert(s.clip_id);
        if (needs_description(s)) {
            return false;
        }
    }
    return std::ranges::all_of(clips->clips, [&](const models::Clip& c) { return analyzed.contains(c.id); });
}

Result<void> AnalyzeStage::run(StageContext& ctx) {
    auto clips = load_document<models::ClipList>(file_of<models::ClipList>(ctx));
    if (!clips) {
        if (clips.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound, "clips.json belum ada. Jalankan tahap ingest dulu: travelcut run " +
                                                       ctx.project + " --to ingest");
        }
        return tl::unexpected(clips.error());
    }
    auto project = load_project(ctx.paths, ctx.project);
    if (!project) {
        return tl::unexpected(project.error());
    }
    const auto transcript = load_document<models::Transcript>(file_of<models::Transcript>(ctx));
    const models::Transcript* speech = transcript ? &*transcript : nullptr;

    const auto project_dir = ctx.paths.project_dir(ctx.project);
    std::error_code ec;
    models::SceneList scenes;
    if (ctx.fresh) {
        fs::remove_all(project_dir / "keyframes", ec);  // only files this stage wrote
    } else if (auto existing = load_document<models::SceneList>(file_of<models::SceneList>(ctx))) {
        scenes = std::move(*existing);  // resume
    }
    std::map<std::string, std::size_t> order;
    for (std::size_t i = 0; i < clips->clips.size(); ++i) {
        order[clips->clips[i].id] = i;
    }
    std::erase_if(scenes.scenes, [&](const models::Scene& s) { return !order.contains(s.clip_id); });
    std::set<std::string> analyzed;
    for (const auto& s : scenes.scenes) {
        analyzed.insert(s.clip_id);
    }
    const auto save = [&]() -> Result<void> {
        std::ranges::stable_sort(scenes.scenes, [&](const models::Scene& a, const models::Scene& b) {
            return std::pair{order.at(a.clip_id), a.start_s} < std::pair{order.at(b.clip_id), b.start_s};
        });
        return save_document(file_of<models::SceneList>(ctx), scenes);
    };

    fs::create_directories(project_dir / "keyframes", ec);
    fs::create_directories(project_dir / "tmp", ec);
    FFmpegRunner ffmpeg(process_, ctx.config.tools);

    // ---- pass 1: scenes, quality, keyframes (no LLM)
    double total = 0.0;
    for (const auto& c : clips->clips) {
        if (!analyzed.contains(c.id)) {
            total += c.duration_s;
        }
    }
    double finished = 0.0;
    for (std::size_t i = 0; i < clips->clips.size(); ++i) {
        const auto& clip = clips->clips[i];
        if (analyzed.contains(clip.id)) {
            continue;
        }
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Analisis dibatalkan.");
        }
        if (!clip.proxy_path) {
            return make_error(ErrorCode::NotFound, "Proxy untuk klip " + clip.id +
                                                       " belum ada. Jalankan: travelcut run " + ctx.project +
                                                       " --from ingest");
        }
        const fs::path proxy = project_dir / *clip.proxy_path;
        const auto label = fs::path(clip.source_path).filename().string();
        const std::string message = std::format("Cek kualitas {}/{}: {}", i + 1, clips->clips.size(), label);
        const double base = total > 0.0 ? kQualityShare * finished / total : 0.0;
        const double share = total > 0.0 ? kQualityShare * clip.duration_s / total : 0.0;
        ctx.report(name(), base, message);

        const auto [dw, dh] = display_size(clip);
        const FrameSize size = analysis_frame_size(dw, dh);
        FrameAnalyzer analyzer(size.width, size.height, kAnalysisFps);
        const double expected_frames = std::max(1.0, clip.duration_s * kAnalysisFps);
        auto frames_done = ffmpeg.stream(
            analysis_frames_args(ctx.config.tools, proxy, size.width, size.height, kAnalysisFps), clip.duration_s,
            [&](std::string_view chunk) {
                analyzer.feed(chunk);
                const double p = std::min(1.0, static_cast<double>(analyzer.frames().size()) / expected_frames);
                ctx.report(name(), base + share * p * 0.8, message);  // NOLINT
            },
            ctx.stop, "menganalisis gambar " + label);
        if (!frames_done) {
            return tl::unexpected(frames_done.error());
        }

        std::vector<AudioWindow> audio;
        if (clip.has_audio) {
            std::string bytes;
            auto audio_done = ffmpeg.stream(
                analysis_audio_args(ctx.config.tools, clip.source_path), clip.duration_s,
                [&](std::string_view chunk) { bytes.append(chunk); }, ctx.stop, "menganalisis suara " + label);
            if (!audio_done) {
                return tl::unexpected(audio_done.error());
            }
            std::vector<float> samples(bytes.size() / sizeof(float));
            std::memcpy(samples.data(), bytes.data(), samples.size() * sizeof(float));
            audio = analyze_audio(samples);
        }

        const auto ranges = detect_scenes(analyzer.frames(), clip.duration_s);
        const auto clip_issues = assess_clip(clip, thresholds_);
        ctx.log.debug("{}: {} frame, {} scene", clip.id, analyzer.frames().size(), ranges.size());
        for (std::size_t k = 0; k < ranges.size(); ++k) {
            const auto& range = ranges[k];
            models::Scene scene;
            scene.id = scene_id(clip.id, k);
            scene.clip_id = clip.id;
            scene.start_s = range.start_s;
            scene.end_s = range.end_s;
            scene.issues = clip_issues;
            for (auto& issue : assess_video(analyzer.frames(), range, size.width, thresholds_)) {
                scene.issues.push_back(std::move(issue));
            }
            for (auto& issue : assess_audio(audio, range, thresholds_)) {
                scene.issues.push_back(std::move(issue));
            }
            const auto times = pick_keyframe_times(analyzer.frames(), range);
            for (std::size_t j = 0; j < times.size(); ++j) {
                const auto stem = std::format("{}-{}", scene.id, j + 1);
                const fs::path png = project_dir / "tmp" / (stem + ".bmp");
                const std::string relative = "keyframes/" + stem + ".jpg";
                auto extracted = ffmpeg.run(keyframe_args(ctx.config.tools, proxy, times[j], png), 1.0, nullptr,
                                            ctx.stop, "mengambil keyframe " + label);
                if (!extracted) {
                    fs::remove(png, ec);
                    return tl::unexpected(extracted.error());
                }
                auto prepared = prepare_keyframe(png, project_dir / relative);
                fs::remove(png, ec);
                if (!prepared) {
                    return tl::unexpected(prepared.error());
                }
                scene.keyframes.push_back(models::Keyframe{times[j], relative, prepared->sharpness,
                                                           prepared->sharpness < thresholds_.blur_major});
            }
            scenes.scenes.push_back(std::move(scene));
        }
        finished += clip.duration_s;
        if (auto saved = save(); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    if (auto saved = save(); !saved) {
        return tl::unexpected(saved.error());
    }

    // ---- pass 2: descriptions from the vision model
    std::vector<std::size_t> pending;
    for (std::size_t i = 0; i < scenes.scenes.size(); ++i) {
        if (needs_description(scenes.scenes[i])) {
            pending.push_back(i);
        }
    }
    const double llm_base = total > 0.0 ? kQualityShare : 0.0;
    std::unique_ptr<ILlmProvider> provider;
    for (std::size_t n = 0; n < pending.size(); ++n) {
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Analisis dibatalkan.");
        }
        auto& scene = scenes.scenes[pending[n]];
        const double done =
            llm_base + (kFull - llm_base) * static_cast<double>(n) / static_cast<double>(pending.size());
        ctx.report(name(), done, std::format("Deskripsi scene {}/{}", n + 1, pending.size()));
        if (!provider) {
            auto made = llm_(kVisionTask);
            if (!made) {
                return tl::unexpected(with_resume_hint(made.error(), ctx.project));
            }
            provider = std::move(*made);
        }
        const auto clip = std::ranges::find_if(clips->clips, [&](const auto& c) { return c.id == scene.clip_id; });
        const auto [dw, dh] = display_size(*clip);
        auto request =
            build_llm_request(kVisionTask, "describe_keyframe",
                              {{"clip_duration", std::format("{:.1f}", clip->duration_s)},
                               {"scene_start", std::format("{:.1f}", scene.start_s)},
                               {"scene_end", std::format("{:.1f}", scene.end_s)},
                               {"theme", theme_name(project->theme)},
                               {"orientation", dh > dw ? "vertikal" : "mendatar"},
                               {"speech", speech_in_range(speech, scene.clip_id, scene.start_s, scene.end_s)}});
        if (!request) {
            return tl::unexpected(request.error());
        }
        auto image = file_to_base64(project_dir / best_keyframe(scene)->path);
        if (!image) {
            return tl::unexpected(image.error());
        }
        request->images_base64.push_back(std::move(*image));
        auto answer = request_json(*provider, *request, ctx.stop);
        if (!answer) {
            if (answer.error().code == ErrorCode::Cancelled) {
                return tl::unexpected(answer.error());
            }
            return tl::unexpected(with_resume_hint(answer.error(), ctx.project));
        }
        scene.description = answer->value.at("description").get<std::string>();
        scene.category = answer->value.at("category").get<models::ShotCategory>();
        const auto& s = answer->value.at("scores");
        scene.scores = models::SceneScores{s.at("beauty").get<double>(), s.at("family").get<double>(),
                                           s.at("moment").get<double>()};
        scenes.generated_by = answer->generated_by;
        if (auto saved = save(); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    ctx.report(name(), kFull, "Analisis selesai");
    return {};
}

}  // namespace tc
