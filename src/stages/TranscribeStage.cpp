#include "stages/TranscribeStage.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <set>
#include <system_error>

#include "core/Config.hpp"
#include "core/Document.hpp"
#include "core/Glossary.hpp"
#include "core/JsonFile.hpp"
#include "core/Speech.hpp"
#include "core/Subtitles.hpp"
#include "services/FFmpeg.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kExtractShare = 0.1;  // part of each clip's progress spent extracting audio

fs::path clips_file(const StageContext& ctx) {
    return ctx.paths.project_file(ctx.project, models::DocumentTraits<models::ClipList>::file_name);
}

fs::path transcript_file(const StageContext& ctx) {
    return ctx.paths.project_file(ctx.project, models::DocumentTraits<models::Transcript>::file_name);
}

SubtitleOptions subtitle_options(const StageContext& ctx) {
    SubtitleOptions options;
    if (auto style = load_style(ctx.paths.style_file())) {
        options.max_chars_per_line = style->subtitles.max_chars_per_line;
        options.max_lines = style->subtitles.max_lines;
    }
    return options;
}

}  // namespace

Result<std::vector<float>> read_f32_samples(const fs::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) {
        return make_error(ErrorCode::Io, "Audio sementara " + file.filename().string() + " tidak bisa dibaca.");
    }
    const auto size = static_cast<std::size_t>(in.tellg());
    std::vector<float> samples(size / sizeof(float));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(samples.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            static_cast<std::streamsize>(samples.size() * sizeof(float)));
    if (!in) {
        return make_error(ErrorCode::Io, "Audio sementara " + file.filename().string() + " terpotong.");
    }
    return samples;
}

bool TranscribeStage::is_complete(const StageContext& ctx) const {
    auto clips = load_document<models::ClipList>(clips_file(ctx));
    auto transcript = load_document<models::Transcript>(transcript_file(ctx));
    if (!clips || !transcript) {
        return false;
    }
    std::set<std::string> done;
    for (const auto& c : transcript->clips) {
        done.insert(c.clip_id);
    }
    return std::ranges::all_of(clips->clips, [&](const models::Clip& c) { return done.contains(c.id); });
}

Result<void> TranscribeStage::run(StageContext& ctx) {
    auto clips = load_document<models::ClipList>(clips_file(ctx));
    if (!clips) {
        if (clips.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound, "clips.json belum ada. Jalankan tahap ingest dulu: travelcut run " +
                                                       ctx.project + " --to ingest");
        }
        return tl::unexpected(clips.error());
    }
    auto glossary = load_glossary(ctx.paths.glossary_file());
    if (!glossary) {
        return tl::unexpected(glossary.error());
    }
    const TranscriptCorrector corrector(*glossary);
    SpeechOptions options;
    options.language = ctx.config.whisper.language;
    options.threads = ctx.config.whisper.threads;
    options.initial_prompt = glossary_prompt(*glossary);
    const auto subtitles = subtitle_options(ctx);

    models::Transcript transcript;
    transcript.language = options.language;
    if (auto existing = load_document<models::Transcript>(transcript_file(ctx));
        !ctx.fresh && existing && existing->language == options.language) {
        transcript = std::move(*existing);  // resume
    }
    std::set<std::string> done;
    for (const auto& c : transcript.clips) {
        done.insert(c.clip_id);
    }
    // Drop results of clips that are no longer in clips.json.
    std::set<std::string> current;
    for (const auto& c : clips->clips) {
        current.insert(c.id);
    }
    std::erase_if(transcript.clips, [&](const models::ClipTranscript& c) { return !current.contains(c.clip_id); });

    double total = 0.0;
    for (const auto& c : clips->clips) {
        if (!done.contains(c.id) && c.has_audio) {
            total += c.duration_s;
        }
    }

    const auto project_dir = ctx.paths.project_dir(ctx.project);
    std::error_code ec;
    fs::create_directories(project_dir / "subtitles", ec);
    fs::create_directories(project_dir / "tmp", ec);
    GpuSlot gpu_slot;  // declared before the engine: released after it
    std::unique_ptr<ISpeechEngine> engine;
    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    double finished = 0.0;
    const auto save = [&]() -> Result<void> {
        std::ranges::sort(transcript.clips, [&](const auto& a, const auto& b) {
            const auto pos = [&](const std::string& id) {
                return std::ranges::find_if(clips->clips, [&](const auto& c) { return c.id == id; }) -
                       clips->clips.begin();
            };
            return pos(a.clip_id) < pos(b.clip_id);
        });
        return save_document(transcript_file(ctx), transcript);
    };

    for (std::size_t i = 0; i < clips->clips.size(); ++i) {
        const auto& clip = clips->clips[i];
        if (done.contains(clip.id)) {
            continue;
        }
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Transkripsi dibatalkan.");
        }
        models::ClipTranscript result;
        result.clip_id = clip.id;
        if (clip.has_audio) {
            const auto label = fs::path(clip.source_path).filename().string();
            const double base = total > 0.0 ? 100.0 * finished / total : 0.0;          // NOLINT
            const double share = total > 0.0 ? 100.0 * clip.duration_s / total : 0.0;  // NOLINT
            const std::string message = std::format("Transkripsi {}/{}: {}", i + 1, clips->clips.size(), label);
            ctx.report(name(), base, message);

            if (!engine) {
                if (gpu_ != nullptr) {
                    auto slot = gpu_->acquire("transkripsi", ctx.log, ctx.stop);
                    if (!slot) {
                        return tl::unexpected(slot.error());
                    }
                    gpu_slot = std::move(*slot);
                }
                auto made = engine_factory_();
                if (!made) {
                    return tl::unexpected(made.error());
                }
                engine = std::move(*made);
                transcript.model = engine->model_name();
            }
            const fs::path audio = project_dir / "tmp" / (clip.id + ".f32");
            auto extracted = ffmpeg.run(
                speech_audio_args(ctx.config.tools, clip.source_path, audio), clip.duration_s,
                [&](double p) { ctx.report(name(), base + share * kExtractShare * p / 100.0, message); },  // NOLINT
                ctx.stop, "mengambil audio " + label);
            if (!extracted) {
                fs::remove(audio, ec);
                return tl::unexpected(extracted.error());
            }
            auto samples = read_f32_samples(audio);
            fs::remove(audio, ec);
            if (!samples) {
                return tl::unexpected(samples.error());
            }
            const auto regions = detect_speech(*samples);
            ctx.log.debug("{}: {} bagian berisi suara", clip.id, regions.size());
            std::size_t region_samples = 0;
            for (const auto& r : regions) {
                region_samples += r.end - r.begin;
            }
            std::size_t processed = 0;
            for (const auto& region : regions) {
                const std::span<const float> part(samples->data() + region.begin,  // NOLINT
                                                  region.end - region.begin);
                const double offset = static_cast<double>(region.begin) / kSpeechSampleRate;
                const auto on_percent = [&](double p) {
                    const double clip_done =
                        (static_cast<double>(processed) + static_cast<double>(part.size()) * p / 100.0) /  // NOLINT
                        static_cast<double>(region_samples);
                    ctx.report(name(), base + share * (kExtractShare + (1.0 - kExtractShare) * clip_done), message);
                };
                auto segments = engine->transcribe(part, options, on_percent, ctx.stop);
                if (!segments) {
                    return tl::unexpected(segments.error());
                }
                if (const auto dropped = drop_hallucinations(*segments); dropped > 0) {
                    ctx.log.info("{}: {} kalimat palsu dari whisper dibuang (bukan ucapan sungguhan)", clip.id,
                                 dropped);
                }
                for (auto& s : *segments) {
                    s.start_s += offset;
                    s.end_s += offset;
                    for (auto& w : s.words) {
                        w.start_s += offset;
                        w.end_s += offset;
                    }
                    result.segments.push_back(std::move(s));
                }
                processed += part.size();
            }
            corrector.correct(result.segments);
            finished += clip.duration_s;
        }
        const auto srt = to_srt(make_cues(result.segments, subtitles));
        if (auto written = write_text_file_atomic(project_dir / "subtitles" / (clip.id + ".srt"), srt); !written) {
            return tl::unexpected(written.error());
        }
        transcript.clips.push_back(std::move(result));
        if (auto saved = save(); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    if (auto saved = save(); !saved) {
        return tl::unexpected(saved.error());
    }
    ctx.report(name(), 100.0, "Transkripsi selesai");  // NOLINT
    return {};
}

}  // namespace tc
