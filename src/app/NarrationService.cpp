#include "app/NarrationService.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>

#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "core/Narration.hpp"
#include "core/PlanValidator.hpp"
#include "core/TimeUtil.hpp"
#include "services/FFmpeg.hpp"
#include "services/NarrationAudio.hpp"
#include "services/RenderArgs.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::array kExtensions = {"webm", "ogg", "oga", "opus", "m4a", "mp4", "aac", "wav", "mp3", "flac"};
constexpr std::size_t kReferenceClips = 4;
constexpr double kReferenceMaxSeconds = 60.0;
constexpr double kMinSpeechSeconds = 2.0;
constexpr double kMinNarrationSeconds = 0.5;
constexpr double kSilence = -70.0;
constexpr double kEps = 1e-6;

fs::path narration_file(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<models::NarrationList>::file_name);
}

Result<void> save_narration(const Paths& paths, const std::string& project, const models::NarrationList& list) {
    return save_document(narration_file(paths, project), list);
}

// The RNNoise model for arnndn: the first *.rnnn file in the models folder.
Result<fs::path> rnnoise_model(const Paths& paths) {
    std::error_code ec;
    std::vector<fs::path> found;
    for (const auto& e : fs::directory_iterator(paths.models_dir(), ec)) {
        if (e.is_regular_file(ec) && e.path().extension() == ".rnnn") {
            found.push_back(e.path());
        }
    }
    if (found.empty()) {
        return make_error(ErrorCode::NotFound,
                          "Filter arnndn butuh model RNNoise (file .rnnn) di folder " + paths.models_dir().string() +
                              ". Unduh misalnya std.rnnn dari github.com/GregorR/rnnoise-models, atau pilih "
                              "filter afftdn.");
    }
    std::ranges::sort(found);
    return found.front();
}

// Cleans `raw` into `output` at `target_lufs`; returns the loudness reached.
Result<double> process_recording(const Paths& paths, const Config& config, IProcessRunner& process, const fs::path& raw,
                                 models::NoiseFilter filter, double target_lufs, const fs::path& output) {
    FFmpegRunner ffmpeg(process, config.tools);
    std::optional<fs::path> working_dir;
    std::string model;
    if (filter == models::NoiseFilter::Arnndn) {
        auto found = rnnoise_model(paths);
        if (!found) {
            return tl::unexpected(found.error());
        }
        working_dir = found->parent_path();  // the filter argument stays a plain file name
        model = found->filename().string();
    }
    const auto absolute = fs::absolute(raw);
    double noise_floor = kDefaultNoiseFloorDb;
    if (filter == models::NoiseFilter::Afftdn) {
        auto log = ffmpeg.run_capture(noise_floor_args(config.tools, absolute), 0.0, {}, {}, "mengukur noise");
        if (!log) {
            return tl::unexpected(log.error());
        }
        noise_floor = parse_noise_floor(*log).value_or(kDefaultNoiseFloorDb);
    }
    const auto chain = narration_clean_filter(filter, model, noise_floor);
    auto measured_text = ffmpeg.run_capture(narration_measure_args(config.tools, absolute, chain, target_lufs), 0.0, {},
                                            {}, "mengukur narasi", working_dir);
    if (!measured_text) {
        return tl::unexpected(measured_text.error());
    }
    auto measured = parse_loudnorm(*measured_text);
    if (!measured) {
        return tl::unexpected(measured.error());
    }
    if (!std::isfinite(measured->input_i) || measured->input_i < kSilence) {
        return make_error(ErrorCode::Validation,
                          "Rekaman narasi tidak bersuara. Periksa mikrofon yang dipilih browser, lalu rekam ulang.");
    }
    const fs::path tmp = output.parent_path() / (output.stem().string() + ".tmp.wav");
    auto applied = ffmpeg.run_capture(
        narration_apply_args(config.tools, absolute, chain, target_lufs, *measured, fs::absolute(tmp)), 0.0, {}, {},
        "membersihkan narasi", working_dir);
    std::error_code ec;
    if (!applied) {
        fs::remove(tmp, ec);
        return tl::unexpected(applied.error());
    }
    fs::rename(tmp, output, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "File " + output.string() + " tidak bisa disimpan.", ec.message());
    }
    if (auto loudness = parse_loudnorm(*applied)) {
        if (const auto& output_i = loudness->output_i) {
            return *output_i;
        }
    }
    return target_lufs;
}

// Every edit plan file of the project, AI snapshots left out.
std::vector<fs::path> plan_files(const Paths& paths, const std::string& project) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(paths.project_dir(project), ec)) {
        const auto name = e.path().filename().string();
        if (name.starts_with("edit_plan") && name.ends_with(".json") && !name.ends_with(".ai.json")) {
            out.push_back(e.path());
        }
    }
    return out;
}

Result<models::NarrationTake> finish_take(const Paths& paths, const Config& config, IProcessRunner& process,
                                          const std::string& project, models::NarrationList& list,
                                          models::NarrationTake take) {
    const auto dir = paths.project_dir(project);
    auto target = narration_reference_lufs(paths, config, process, project, list);
    if (!target) {
        return tl::unexpected(target.error());
    }
    auto reached = process_recording(paths, config, process, dir / take.raw_file, take.noise_filter, *target,
                                     dir / take.processed_file);
    if (!reached) {
        return tl::unexpected(reached.error());
    }
    auto duration = wav_duration(dir / take.processed_file);
    if (!duration) {
        return tl::unexpected(duration.error());
    }
    if (*duration < kMinNarrationSeconds) {
        return make_error(ErrorCode::Validation, "Rekaman narasi terlalu pendek. Rekam paling tidak satu kalimat.");
    }
    if (*duration > kNarrationMaxSeconds + kEps) {
        return make_error(ErrorCode::Validation,
                          std::format("Rekaman narasi {:.0f} detik; paling lama {:.0f} detik. Pecah menjadi beberapa "
                                      "rekaman.",
                                      *duration, kNarrationMaxSeconds));
    }
    take.duration_s = std::round(*duration * 1000.0) / 1000.0;  // NOLINT(readability-magic-numbers)
    take.loudness_lufs = *reached;
    take.target_lufs = *target;
    return take;
}

}  // namespace

bool narration_extension_allowed(std::string_view extension) {
    std::string ext(extension);
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::ranges::find(kExtensions, ext) != kExtensions.end();
}

Result<models::NarrationList> load_narration(const Paths& paths, const std::string& project) {
    auto loaded = load_document<models::NarrationList>(narration_file(paths, project));
    if (!loaded && loaded.error().code == ErrorCode::NotFound) {
        return models::NarrationList{};
    }
    return loaded;
}

Result<double> narration_reference_lufs(const Paths& paths, const Config& config, IProcessRunner& process,
                                        const std::string& project, models::NarrationList& list) {
    if (list.reference_lufs) {
        return *list.reference_lufs;
    }
    auto clips = load_document<models::ClipList>(
        paths.project_file(project, models::DocumentTraits<models::ClipList>::file_name));
    auto transcript = load_document<models::Transcript>(
        paths.project_file(project, models::DocumentTraits<models::Transcript>::file_name));
    std::vector<double> levels;
    if (clips && transcript) {
        struct Talk {
            const models::Clip* clip;
            double first;
            double last;
            double speech;
        };
        std::vector<Talk> talks;
        for (const auto& tc : transcript->clips) {
            const auto clip = std::ranges::find_if(clips->clips, [&](const auto& c) { return c.id == tc.clip_id; });
            if (clip == clips->clips.end() || !clip->has_audio || tc.segments.empty()) {
                continue;
            }
            Talk t{&*clip, tc.segments.front().start_s, tc.segments.back().end_s, 0.0};
            for (const auto& s : tc.segments) {
                t.speech += s.end_s - s.start_s;
            }
            if (t.speech >= kMinSpeechSeconds) {
                talks.push_back(t);
            }
        }
        std::ranges::sort(talks, [](const Talk& a, const Talk& b) { return a.speech > b.speech; });
        FFmpegRunner ffmpeg(process, config.tools);
        for (std::size_t i = 0; i < talks.size() && i < kReferenceClips; ++i) {
            const auto& t = talks[i];
            const double length = std::min(kReferenceMaxSeconds, t.last - t.first);
            auto out = ffmpeg.run_capture(speech_level_args(config.tools, t.clip->source_path, t.first, length), 0.0,
                                          {}, {}, "mengukur suara klip");
            if (!out) {
                continue;  // one unreadable clip does not stop the recording
            }
            if (auto m = parse_loudnorm(*out); m && std::isfinite(m->input_i) && m->input_i > kSilence) {
                levels.push_back(m->input_i);
            }
        }
    }
    double reference = kNarrationFallbackLufs;
    if (!levels.empty()) {
        std::ranges::sort(levels);
        reference = levels[levels.size() / 2];
    }
    reference = std::clamp(std::round(reference * 10.0) / 10.0,  // NOLINT(readability-magic-numbers)
                           kNarrationMinLufs, kNarrationMaxLufs);
    list.reference_lufs = reference;
    return reference;
}

Result<models::NarrationTake> add_narration(const Paths& paths, const Config& config, IProcessRunner& process,
                                            const std::string& project, const NarrationInput& input,
                                            std::string_view bytes) {
    if (!fs::is_directory(paths.project_dir(project))) {
        return make_error(ErrorCode::NotFound, "Proyek " + project + " tidak ditemukan.");
    }
    if (!narration_extension_allowed(input.extension)) {
        return make_error(ErrorCode::InvalidArgument,
                          "Format rekaman \"" + input.extension +
                              "\" tidak dikenal. Pakai webm, ogg, m4a, mp4, wav, mp3, atau flac.");
    }
    if (bytes.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Rekaman narasi kosong. Rekam ulang.");
    }
    auto list = load_narration(paths, project);
    if (!list) {
        return tl::unexpected(list.error());
    }
    models::NarrationTake take;
    take.id = next_take_id(*list, input.slot);
    take.slot = input.slot;
    take.label = input.label;
    take.noise_filter = input.filter;
    take.raw_file = "narration/" + take.id + ".raw." + input.extension;
    take.processed_file = "narration/" + take.id + ".wav";
    take.created_at = now_iso8601_utc();
    const auto dir = paths.project_dir(project);
    std::error_code ec;
    fs::create_directories(dir / "narration", ec);
    if (auto w = write_text_file_atomic(dir / take.raw_file, std::string(bytes)); !w) {
        return tl::unexpected(w.error());
    }
    const auto raw = dir / take.raw_file;
    auto done = finish_take(paths, config, process, project, *list, std::move(take));
    if (!done) {
        fs::remove(raw, ec);
        return tl::unexpected(done.error());
    }
    list->takes.push_back(*done);
    if (auto saved = save_narration(paths, project, *list); !saved) {
        return tl::unexpected(saved.error());
    }
    return done;
}

Result<models::NarrationTake> reprocess_narration(const Paths& paths, const Config& config, IProcessRunner& process,
                                                  const std::string& project, const std::string& take_id,
                                                  models::NoiseFilter filter) {
    auto list = load_narration(paths, project);
    if (!list) {
        return tl::unexpected(list.error());
    }
    const auto it = std::ranges::find_if(list->takes, [&](const auto& t) { return t.id == take_id; });
    if (it == list->takes.end()) {
        return make_error(ErrorCode::NotFound, "Rekaman narasi " + take_id + " tidak ditemukan.");
    }
    auto take = *it;
    take.noise_filter = filter;
    auto done = finish_take(paths, config, process, project, *list, std::move(take));
    if (!done) {
        return tl::unexpected(done.error());
    }
    *std::ranges::find_if(list->takes, [&](const auto& t) { return t.id == take_id; }) = *done;
    if (auto saved = save_narration(paths, project, *list); !saved) {
        return tl::unexpected(saved.error());
    }
    // Placed segments follow the new length.
    auto clips = load_document<models::ClipList>(
        paths.project_file(project, models::DocumentTraits<models::ClipList>::file_name));
    for (const auto& file : plan_files(paths, project)) {
        auto plan = load_document<models::EditPlan>(file);
        if (!plan || !clips) {
            continue;
        }
        bool changed = false;
        for (auto& section : plan->sections) {
            for (auto& seg : section.segments) {
                if (seg.narration_id != take_id) {
                    continue;
                }
                const auto clip =
                    std::ranges::find_if(clips->clips, [&](const auto& c) { return c.id == seg.clip_id; });
                const double limit = clip == clips->clips.end() ? 0.0 : clip->duration_s;
                seg.start_s = std::max(0.0, std::min(seg.start_s, limit - done->duration_s));
                seg.end_s = seg.start_s + done->duration_s;
                changed = true;
            }
        }
        if (changed) {
            if (auto saved = save_document(file, *plan); !saved) {
                return tl::unexpected(saved.error());
            }
        }
    }
    return done;
}

Result<void> delete_narration(const Paths& paths, const std::string& project, const std::string& take_id) {
    auto list = load_narration(paths, project);
    if (!list) {
        return tl::unexpected(list.error());
    }
    const auto it = std::ranges::find_if(list->takes, [&](const auto& t) { return t.id == take_id; });
    if (it == list->takes.end()) {
        return make_error(ErrorCode::NotFound, "Rekaman narasi " + take_id + " tidak ditemukan.");
    }
    const auto dir = paths.project_dir(project);
    for (const auto& file : plan_files(paths, project)) {
        auto plan = load_document<models::EditPlan>(file);
        if (plan && remove_narration(*plan, take_id)) {
            if (auto saved = save_document(file, *plan); !saved) {
                return tl::unexpected(saved.error());
            }
        }
    }
    std::error_code ec;
    fs::remove(dir / it->raw_file, ec);
    fs::remove(dir / it->processed_file, ec);
    list->takes.erase(it);
    return save_narration(paths, project, *list);
}

Result<PlanCheck> place_narration_take(const Paths& paths, const std::string& project, const std::string& take_id,
                                       const NarrationPlacement& placement) {
    auto inputs = load_plan_inputs(paths, project, placement.format);
    if (!inputs) {
        return tl::unexpected(inputs.error());
    }
    const auto& narration = inputs->narration;
    const auto* take = narration ? find_take(*narration, take_id) : nullptr;
    if (take == nullptr) {
        return make_error(ErrorCode::NotFound, "Rekaman narasi " + take_id + " tidak ditemukan.");
    }
    const auto file = inputs->plan_file(paths);
    auto plan = load_document<models::EditPlan>(file);
    if (!plan) {
        if (plan.error().code == ErrorCode::NotFound) {
            return make_error(
                ErrorCode::NotFound,
                "Rencana edit belum ada. Jalankan dulu tahap rencana edit: travelcut run " + project + " --to plan");
        }
        return tl::unexpected(plan.error());
    }
    const auto current = narration_place(*plan, take_id);
    NarrationPlace place = current.value_or(default_place(*plan, take->slot, inputs->format.cards.biaya));
    if (placement.section_id) {
        place.section_id = *placement.section_id;
        place.position = placement.position.value_or(0);
    } else if (placement.position) {
        place.position = *placement.position;
    }
    std::optional<BrollPick> picture;
    if (placement.clip_id) {
        const auto clip =
            std::ranges::find_if(inputs->clips.clips, [&](const auto& c) { return c.id == *placement.clip_id; });
        if (clip == inputs->clips.clips.end()) {
            return make_error(ErrorCode::NotFound, "Klip " + *placement.clip_id + " tidak ditemukan.");
        }
        if (clip->duration_s + kEps < take->duration_s) {
            return make_error(ErrorCode::Validation,
                              std::format("Klip {} hanya {:.1f} detik; narasinya {:.1f} detik. Pilih klip yang lebih "
                                          "panjang.",
                                          clip->id, clip->duration_s, take->duration_s));
        }
        const double start = std::clamp(placement.start_s.value_or(0.0), 0.0, clip->duration_s - take->duration_s);
        picture = BrollPick{clip->id, start, start + take->duration_s, 0.0};
    } else if (current) {
        const auto& section =
            *std::ranges::find_if(plan->sections, [&](const auto& s) { return s.id == current->section_id; });
        const auto& seg = section.segments.at(current->position);
        picture = BrollPick{seg.clip_id, seg.start_s, seg.start_s + take->duration_s, 0.0};
    } else {
        auto without = *plan;
        remove_narration(without, take_id);
        const auto& transcript = inputs->transcript;
        picture =
            pick_broll(inputs->clips, transcript ? &*transcript : nullptr, without, place.section_id, take->duration_s);
        if (!picture) {
            return make_error(ErrorCode::Validation,
                              std::format("Tidak ada klip sepanjang {:.1f} detik untuk gambar narasi ini. Rekam narasi "
                                          "yang lebih pendek.",
                                          take->duration_s));
        }
    }
    if (auto placed = place_narration(*plan, *take, place, *picture); !placed) {
        return tl::unexpected(placed.error());
    }
    const auto ctx = inputs->context(plan->target_duration_s);
    tidy_plan(*plan, ctx);
    if (auto saved = save_document(file, *plan); !saved) {
        return tl::unexpected(saved.error());
    }
    auto issues = validate_plan(*plan, ctx);
    return PlanCheck{std::move(*plan), std::move(issues)};
}

Result<PlanCheck> unplace_narration_take(const Paths& paths, const std::string& project, const std::string& take_id,
                                         const std::string& format) {
    auto inputs = load_plan_inputs(paths, project, format);
    if (!inputs) {
        return tl::unexpected(inputs.error());
    }
    const auto file = inputs->plan_file(paths);
    auto plan = load_document<models::EditPlan>(file);
    if (!plan) {
        return tl::unexpected(plan.error());
    }
    if (!remove_narration(*plan, take_id)) {
        return make_error(ErrorCode::NotFound, "Narasi " + take_id + " tidak ada di rencana edit ini.");
    }
    const auto ctx = inputs->context(plan->target_duration_s);
    tidy_plan(*plan, ctx);
    if (auto saved = save_document(file, *plan); !saved) {
        return tl::unexpected(saved.error());
    }
    auto issues = validate_plan(*plan, ctx);
    return PlanCheck{std::move(*plan), std::move(issues)};
}

}  // namespace tc
