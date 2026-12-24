#include "stages/RenderStage.hpp"

#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <set>

#include <opencv2/imgcodecs.hpp>

#include "core/Brand.hpp"
#include "core/Cards.hpp"
#include "core/ColorMatch.hpp"
#include "core/Config.hpp"
#include "core/Document.hpp"
#include "core/Hash.hpp"
#include "core/ImageSize.hpp"
#include "core/MusicCatalog.hpp"
#include "core/Narration.hpp"
#include "core/Subtitles.hpp"
#include "core/TimeUtil.hpp"
#include "core/Timeline.hpp"
#include "services/FFmpeg.hpp"
#include "services/Magick.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PlanStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kSegmentsShare = 55.0;
constexpr double kSectionsShare = 3.0;
constexpr double kFinalShare = 30.0;
constexpr double kMeasureShare = 5.0;
constexpr double kFull = 100.0;
constexpr double kTextStart = 0.5;
constexpr double kTextEndGap = 0.3;
constexpr double kMinTextTime = 1.0;
constexpr double kDiskMargin = 1.2;
constexpr double kFinalBytesPerSecond = 9.0e6;
constexpr double kPreviewBytesPerSecond = 1.5e6;
constexpr double kTextHeightShare = 0.05;  // location text: 5% of the picture height
constexpr double kLineHeight = 1.3;        // rendered caption height per line, in point sizes
constexpr int kRenderVersion =
    5;  // 2: end-screen background (6B); 3: cards, crop (9); 4: brand, colour, narration (13); 5: sound length
constexpr double kCardStart = 0.5;
constexpr double kCardTime = 8.0;     // seconds a card stays on screen
constexpr double kMinCardTime = 3.0;  // shorter segments do not get a card
constexpr double kCropFps = 2.0;      // frames a second the person detector looks at
constexpr double kWideTolerance = 1.02;
constexpr double kIntroMaxSeconds = 3.0;  // the animated logo is cut to this (logo rule in quality.yaml)
constexpr double kTextWidthShare = 0.6;

// Everything a render depends on, loaded from the project; no external programs run here.
// An on-screen card (costs, kids' rating) and the section it belongs in.
struct CardJob {
    std::string kind;  // "kartu_biaya", "kartu_nilai_anak"
    std::string section;
    CardContent content;
};

struct RenderJob {
    std::vector<CardJob> cards;
    BrandAssets brand;
    ResolvedFont body_font;
    models::ColorMatch colors;
    PlanInputs inputs;
    models::EditPlan plan;
    models::MusicPlan music;
    Style style;
    std::optional<models::Transcript> transcript;
    Timeline timeline;
    std::string hash;
    std::string base_name;  // "<project>.<format>[.preview]"
    fs::path info_file;
    fs::path output;
    fs::path srt;
    fs::path temp_dir;
    bool burn{false};
};

Result<RenderJob> prepare(const StageContext& ctx, const RenderOptions& options) {
    RenderJob job;
    auto inputs = load_plan_inputs(ctx.paths, ctx.project, options.format);
    if (!inputs) {
        return tl::unexpected(inputs.error());
    }
    job.inputs = std::move(*inputs);
    auto check = load_valid_plan(ctx.paths, job.inputs);
    if (!check) {
        return tl::unexpected(check.error());
    }
    job.plan = std::move(check->plan);
    const auto music_file = job.inputs.output_file(ctx.paths, models::DocumentTraits<models::MusicPlan>::file_name);
    auto music = load_document<models::MusicPlan>(music_file);
    if (!music || music->plan_hash != plan_fingerprint(job.plan) || music->format != job.inputs.output) {
        return make_error(ErrorCode::NotFound,
                          "Pilihan musik belum dibuat untuk rencana edit ini. Jalankan: "
                          "travelcut render " +
                              ctx.project + (options.preview ? " --preview" : ""));
    }
    job.music = std::move(*music);
    auto style = load_style(ctx.paths.style_file());
    if (!style) {
        return tl::unexpected(style.error());
    }
    job.style = std::move(*style);
    job.brand = scan_brand(ctx.paths.brand_dir());
    job.body_font = resolve_font(job.brand, job.style.fonts.body, "teks");
    auto colors = ensure_color_match(ctx.paths, ctx.project);
    if (!colors) {
        return tl::unexpected(colors.error());
    }
    job.colors = std::move(*colors);
    job.transcript = job.inputs.transcript;
    job.burn = options.burn_subtitles.value_or(ctx.config.render.burn_subtitles);
    job.timeline = make_timeline(job.plan, ctx.config.render.transition_s);
    const auto& cards = job.inputs.format.cards;
    if (cards.biaya) {
        if (auto costs = load_document<models::Costs>(
                ctx.paths.project_file(ctx.project, models::DocumentTraits<models::Costs>::file_name));
            costs && costs->show_card) {
            if (auto content = cost_card(*costs)) {
                job.cards.push_back({"kartu_biaya", *cards.biaya, std::move(*content)});
            }
        }
    }
    if (cards.nilai_anak) {
        if (auto rating = load_document<models::KidsRating>(
                ctx.paths.project_file(ctx.project, models::DocumentTraits<models::KidsRating>::file_name));
            rating && rating->show_card) {
            if (auto content = kids_card(*rating)) {
                job.cards.push_back({"kartu_nilai_anak", *cards.nilai_anak, std::move(*content)});
            }
        }
    }

    const auto& fmt = job.inputs.output;
    job.base_name = ctx.project + "." + fmt + (options.preview ? ".preview" : "");
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    job.info_file = project_dir / models::render_info_file(fmt, options.preview);
    job.output = project_dir / "output" / (job.base_name + ".mp4");
    job.srt = project_dir / "output" / (job.base_name + ".srt");
    job.temp_dir = project_dir / "render" / (fmt + (options.preview ? "-preview" : ""));

    nlohmann::json key = {{"plan", plan_fingerprint(job.plan)},
                          {"music", nlohmann::json(job.music).dump()},
                          {"preview", options.preview},
                          {"aspect", job.inputs.format.aspect},
                          {"theme", job.inputs.project.theme},
                          {"transition", ctx.config.render.transition_s},
                          {"burn", job.burn},
                          {"text", nlohmann::json(job.style.location_text).dump()},
                          {"font", job.body_font.path},
                          {"color", job.style.colors.text},
                          {"end_screen", job.inputs.format.end_screen_s},
                          {"wide_clips", job.inputs.format.wide_clips},
                          {"person_model", person_model_files(ctx.paths.models_dir(), ctx.config.shorts).has_value()},
                          {"version", kRenderVersion}};
    for (const auto& c : job.cards) {
        key["cards"].push_back({c.kind, c.section, c.content.title});
        for (const auto& l : c.content.lines) {
            key["cards"].push_back({l.left, l.right});
        }
    }
    // A new or changed brand file, camera correction or recording renders again.
    std::error_code ec;
    const auto stamp = [&ec](const fs::path& file) {
        return nlohmann::json{file.filename().string(), fs::file_size(file, ec),
                              fs::last_write_time(file, ec).time_since_epoch().count()};
    };
    for (const auto& file : {job.brand.logo, job.brand.intro, job.brand.outro, job.brand.end_screen}) {
        if (file) {
            key["brand"].push_back(stamp(*file));
        }
    }
    if (color_match_active(job.colors)) {
        for (const auto& d : job.colors.devices) {
            key["colors"].push_back({d.device, color_fix_filter(d)});
        }
    }
    if (job.inputs.narration) {
        for (const auto& take : job.inputs.narration->takes) {
            if (const auto file = ctx.paths.project_dir(ctx.project) / take.processed_file; fs::exists(file, ec)) {
                key["narration"].push_back(stamp(file));
            }
        }
    }
    for (const auto& c : job.inputs.clips.clips) {
        key["clips"].push_back(c.source_path);
    }
    job.hash = fingerprint(key.dump());
    return job;
}

const models::Clip* find_clip(const PlanInputs& in, const std::string& id) {
    const auto it = std::ranges::find_if(in.clips.clips, [&](const auto& c) { return c.id == id; });
    return it == in.clips.clips.end() ? nullptr : &*it;
}

std::string file_key(const std::vector<std::string>& args) {
    std::string joined;
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {  // the output path is not part of the key
        joined += args[i] + '\n';
    }
    return fingerprint(joined).substr(0, 12);  // NOLINT(readability-magic-numbers)
}

Result<void> write_text(const fs::path& file, const std::string& text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) {
        return make_error(ErrorCode::Io, "File " + file.string() + " tidak bisa ditulis.");
    }
    return {};
}

// Where a card goes: the longest segment of its section that shows the whole card before the
// end screen and has no location text (else any long enough one). Without such a segment, the
// last fitting segment of an earlier section. Returns (section, segment) or nothing.
std::optional<std::pair<std::size_t, std::size_t>> card_slot(
    const RenderJob& job, const std::string& section, const std::set<std::pair<std::size_t, std::size_t>>& taken) {
    const double end_screen_from = job.timeline.duration_s - job.inputs.format.end_screen_s;
    std::size_t index = 0;
    struct Candidate {
        std::size_t si, gi;
        double length;
        bool text;
    };
    std::vector<Candidate> in_section;
    std::optional<Candidate> earlier;
    std::optional<std::size_t> section_index;
    for (std::size_t si = 0; si < job.plan.sections.size(); ++si) {
        const auto& sec = job.plan.sections[si];
        if (sec.id == section) {
            section_index = si;
        }
        for (std::size_t gi = 0; gi < sec.segments.size(); ++gi, ++index) {
            const auto& seg = sec.segments[gi];
            const double length = seg.end_s - seg.start_s;
            const double start = index < job.timeline.segments.size() ? job.timeline.segments[index].start_s : 0.0;
            const double shown = std::min(kCardTime, length - kCardStart);
            const bool fits = shown >= kMinCardTime && start + kCardStart + shown <= end_screen_from + 1e-6 &&
                              !taken.contains({si, gi});
            if (!fits) {
                continue;
            }
            const Candidate c{si, gi, length, seg.location_text.has_value() && !seg.location_text->empty()};
            if (sec.id == section) {
                in_section.push_back(c);
            } else if (!section_index) {
                earlier = c;  // last fitting segment before the section
            }
        }
    }
    if (!section_index) {
        return std::nullopt;  // the plan left the section out
    }
    if (!in_section.empty()) {
        const auto best = std::ranges::max_element(in_section, [](const Candidate& a, const Candidate& b) {
            return std::tuple(!a.text, a.length) < std::tuple(!b.text, b.length);
        });
        return std::pair{best->si, best->gi};
    }
    if (earlier) {
        return std::pair{earlier->si, earlier->gi};
    }
    return std::nullopt;
}

// Runs ffmpeg into `target` through a temporary name, so a half-written file is never reused.
Result<std::string> produce(FFmpegRunner& ffmpeg, std::vector<std::string> args, const fs::path& target,
                            double duration, const PercentCallback& on_percent, const std::stop_token& stop,
                            std::string_view label, const std::optional<fs::path>& working_dir = std::nullopt) {
    const fs::path tmp = target.parent_path() / (target.stem().string() + ".tmp" + target.extension().string());
    args.back() = tmp.string();
    auto run = ffmpeg.run_capture(args, duration, on_percent, stop, label, working_dir);
    if (!run) {
        std::error_code ec;
        fs::remove(tmp, ec);
        return tl::unexpected(run.error());
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "File " + target.string() + " tidak bisa disimpan.", ec.message());
    }
    return std::move(*run);
}

std::string gb(std::uint64_t bytes) {
    return std::format("{:.1f} GB", static_cast<double>(bytes) / 1e9);  // NOLINT(readability-magic-numbers)
}

}  // namespace

std::uint64_t render_disk_estimate(double duration_s, bool preview) {
    const double per_second = preview ? kPreviewBytesPerSecond : kFinalBytesPerSecond;
    return static_cast<std::uint64_t>(duration_s * per_second * kDiskMargin);
}

bool RenderStage::is_complete(const StageContext& ctx) const {
    auto job = prepare(ctx, options_);
    if (!job) {
        return false;
    }
    auto info = load_document<models::RenderInfo>(job->info_file);
    std::error_code ec;
    return info && info->input_hash == job->hash && fs::is_regular_file(job->output, ec);
}

Result<VideoEncoder> RenderStage::pick_encoder(const StageContext& ctx, FFmpegRunner& ffmpeg) const {
    const auto& wanted = ctx.config.render.encoder;
    if (wanted == "libx264") {
        return VideoEncoder::X264;
    }
    auto probe = process_.run(nvenc_probe_args(ffmpeg.tools()), ProcessOptions::with_timeout(std::chrono::seconds(30)));
    const bool works = probe && probe->exit_code == 0;
    if (works) {
        return VideoEncoder::Nvenc;
    }
    if (wanted == "nvenc") {
        ctx.log.warn(
            "NVENC diminta di config.yaml tetapi tidak bisa dipakai di komputer ini; render memakai CPU "
            "(libx264).");
    }
    return VideoEncoder::X264;
}

Result<void> RenderStage::run(StageContext& ctx) {
    auto prepared = prepare(ctx, options_);
    if (!prepared) {
        return tl::unexpected(prepared.error());
    }
    RenderJob& job = *prepared;
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    std::vector<std::string> warnings = job.music.warnings;

    // ---- disk space
    const auto needed = render_disk_estimate(job.timeline.duration_s, options_.preview);
    if (const auto free = system_.free_disk_bytes(project_dir); free && *free < needed) {
        return make_error(ErrorCode::Io, "Ruang disk tidak cukup untuk render: perlu sekitar " + gb(needed) +
                                             ", tersedia " + gb(*free) +
                                             ". Kosongkan disk atau pindahkan folder data dengan --data-dir.");
    }
    std::error_code ec;
    fs::create_directories(job.temp_dir, ec);
    fs::create_directories(job.output.parent_path(), ec);

    // ---- GPU: one heavy job at a time, Ollama's models out of memory first
    GpuSlot gpu_slot;
    if (gpu_ != nullptr) {
        auto slot = gpu_->acquire("render", ctx.log, ctx.stop);
        if (!slot) {
            return tl::unexpected(slot.error());
        }
        gpu_slot = std::move(*slot);
    }
    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    auto encoder = pick_encoder(ctx, ffmpeg);
    if (!encoder) {
        return tl::unexpected(encoder.error());
    }
    auto settings = render_settings(job.inputs.format.aspect, options_.preview, *encoder, job.inputs.project.theme);
    ctx.log.info(
        "Render {}x{} {} fps dengan {}, {:.0f} dtk, preset warna {}", settings.width, settings.height, settings.fps,
        encoder_name(*encoder), job.timeline.duration_s,
        color_preset_name(job.inputs.project.theme).empty() ? "-" : color_preset_name(job.inputs.project.theme));

    // ---- segments
    std::set<std::string> keep;  // files in temp_dir that belong to this render
    std::vector<std::vector<std::string>> section_files(job.plan.sections.size());
    double done = 0.0;
    const double total = std::max(job.timeline.duration_s, 1.0);
    if (!job.body_font.warning.empty()) {
        warnings.push_back(job.body_font.warning);
        ctx.log.warn("{}", warnings.back());
    }
    const bool own_font = !job.body_font.path.empty();
    TextImageStyle text_style{job.style.colors.text.empty() ? "#FFFFFF" : job.style.colors.text,
                              own_font ? job.body_font.path : default_text_font(),
                              static_cast<int>(std::lround(settings.height * kTextHeightShare)),
                              static_cast<int>(std::lround(settings.width * kTextWidthShare))};
    bool magick_failed = false;
    std::vector<models::TextPlacement> overlays;

    // ---- cards: one PNG each, laid over the chosen segment
    struct PlacedCard {
        const CardJob* card{nullptr};
        fs::path png;
    };
    std::map<std::pair<std::size_t, std::size_t>, PlacedCard> card_at;
    {
        std::set<std::pair<std::size_t, std::size_t>> taken;
        const CardStyle card_style{own_font ? job.body_font.path : default_text_font(),
                                   job.style.colors.text.empty() ? "#FFFFFF" : job.style.colors.text,
                                   job.style.colors.accent.empty() ? "#FFC107" : job.style.colors.accent};
        for (const auto& card : job.cards) {
            const auto slot = card_slot(job, card.section, taken);
            if (!slot) {
                warnings.push_back("Kartu " + card.content.title + " tidak ditampilkan: bagian \"" + card.section +
                                   "\" tidak ada di rencana edit atau potongannya terlalu pendek.");
                ctx.log.warn("{}", warnings.back());
                continue;
            }
            auto make = [&](const CardStyle& st, const fs::path& out) {
                return card_args(ctx.config.tools, card.content, st, settings.width, settings.height, out);
            };
            const auto png = job.temp_dir / ("card-" + file_key(make(card_style, "x.png")) + ".png");
            keep.insert(png.filename().string());
            if (!fs::exists(png)) {
                auto made = process_.run(make(card_style, png), ProcessOptions::with_timeout(std::chrono::seconds(60)));
                if ((!made || made->exit_code != 0) && !own_font) {
                    CardStyle plain = card_style;
                    plain.font.clear();  // the default font is missing: let ImageMagick choose
                    made = process_.run(make(plain, png), ProcessOptions::with_timeout(std::chrono::seconds(60)));
                }
                if (!made || made->exit_code != 0) {
                    warnings.push_back("Kartu " + card.content.title +
                                       " tidak bisa dibuat dengan ImageMagick (magick). Jalankan travelcut doctor.");
                    ctx.log.warn("{}", warnings.back());
                    continue;
                }
            }
            taken.insert(*slot);
            card_at[*slot] = {&card, png};
        }
    }

    // ---- crop for wide clips in a vertical video
    const bool crop_wide = job.inputs.format.portrait() && job.inputs.format.wide_clips != WideClips::BlurBackground;
    std::unique_ptr<IPersonDetector> detector;
    bool detector_tried = false;
    const auto crop_for = [&](const models::Clip& clip, const SegmentSource& src) -> Result<std::vector<CropKey>> {
        std::vector<CropKey> middle{{0.0, 0.5}};
        if (job.inputs.format.wide_clips != WideClips::FollowPeople) {
            return middle;
        }
        if (!detector_tried) {
            detector_tried = true;
            auto factory = detector_ ? detector_ : dnn_person_detector(ctx.paths.models_dir(), ctx.config.shorts);
            if (auto made = factory()) {
                detector = std::move(*made);
            } else {
                warnings.push_back(made.error().message);
                ctx.log.warn("{}", made.error().message);
            }
        }
        if (!detector) {
            return middle;
        }
        // The proxy is enough to find people and much faster to read.
        SegmentSource frames_src = src;
        if (clip.proxy_path) {
            if (const auto proxy = project_dir / *clip.proxy_path; fs::is_regular_file(proxy)) {
                frames_src.file = proxy;
            }
        }
        const auto key_args = crop_frames_args(ctx.config.tools, frames_src, kCropFps, "x.jpg");
        const auto dir = job.temp_dir / ("crop-" + file_key(key_args));
        keep.insert(dir.filename().string());
        std::error_code dir_ec;
        if (!fs::exists(dir / "done", dir_ec)) {
            fs::remove_all(dir, dir_ec);
            fs::create_directories(dir, dir_ec);
            auto run = ffmpeg.run_capture(crop_frames_args(ctx.config.tools, frames_src, kCropFps, dir / "f%04d.jpg"),
                                          src.duration_s, {}, ctx.stop, "mengambil frame untuk crop");
            if (!run) {
                return tl::unexpected(run.error());
            }
            if (auto marked = write_text(dir / "done", ""); !marked) {
                return tl::unexpected(marked.error());
            }
        }
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(dir, dir_ec)) {
            if (e.path().extension() == ".jpg") {
                files.push_back(e.path());
            }
        }
        std::ranges::sort(files);
        std::vector<CropSample> samples;
        for (std::size_t i = 0; i < files.size(); ++i) {
            CropSample sample{static_cast<double>(i) / kCropFps, {}};
            if (auto people = detector->detect(cv::imread(files[i].string()))) {
                sample.people = std::move(*people);
            }
            samples.push_back(std::move(sample));
        }
        const double window = (static_cast<double>(settings.width) / settings.height) /
                              (static_cast<double>(src.width) / std::max(1, src.height));
        return crop_path(samples, window);
    };

    std::size_t index = 0;
    for (std::size_t si = 0; si < job.plan.sections.size(); ++si) {
        for (std::size_t gi = 0; gi < job.plan.sections[si].segments.size(); ++gi) {
            const auto& seg = job.plan.sections[si].segments[gi];
            ++index;
            if (ctx.stop.stop_requested()) {
                return make_error(ErrorCode::Cancelled, "Render dibatalkan.");
            }
            const auto* clip = find_clip(job.inputs, seg.clip_id);
            SegmentSource source{clip->source_path, seg.start_s,  seg.end_s - seg.start_s,
                                 clip->width,       clip->height, clip->has_audio,
                                 std::nullopt,      "",           std::nullopt};
            if (color_match_active(job.colors)) {
                if (const auto* device = device_color(job.colors, clip->device)) {
                    source.color_fix = color_fix_filter(*device);
                }
            }
            if (seg.kind == models::SegmentKind::Narration) {
                const auto* take = job.inputs.narration && seg.narration_id
                                       ? find_take(*job.inputs.narration, *seg.narration_id)
                                       : nullptr;
                const auto voice = take != nullptr ? project_dir / take->processed_file : fs::path();
                if (take == nullptr || !fs::is_regular_file(voice, ec)) {
                    return make_error(ErrorCode::NotFound,
                                      "Rekaman narasi " + seg.narration_id.value_or("") +
                                          " tidak ditemukan. Rekam ulang di halaman Narasi & Warna, atau hapus "
                                          "narasinya dari rencana edit.");
                }
                source.voice = voice;
            }
            if (crop_wide && clip->height > 0 &&
                static_cast<double>(clip->width) / clip->height >
                    kWideTolerance * settings.width / static_cast<double>(settings.height)) {
                auto keys = crop_for(*clip, source);
                if (!keys) {
                    return tl::unexpected(keys.error());
                }
                source.crop = std::move(*keys);
            }
            std::optional<TextOverlay> overlay;
            const double seg_at =
                index <= job.timeline.segments.size() ? job.timeline.segments[index - 1].start_s : 0.0;
            if (const auto placed = card_at.find({si, gi}); placed != card_at.end()) {
                const double from = std::min(kCardStart, source.duration_s / 4.0);
                const double to = std::min(source.duration_s - kTextEndGap, from + kCardTime);
                overlay = TextOverlay{placed->second.png, from, to, OverlayPlace::Center};
                const auto size = card_size(placed->second.card->content, settings.width, settings.height);
                overlays.push_back({placed->second.card->kind, placed->second.card->content.title, seg_at + from,
                                    seg_at + to, (settings.width - size.width) / 2, (settings.height - size.height) / 2,
                                    size.width, size.height,
                                    static_cast<int>(placed->second.card->content.lines.size() + 1)});
            } else if (seg.location_text && !seg.location_text->empty() && !magick_failed) {
                const auto png_args = location_text_args(ctx.config.tools, *seg.location_text, text_style, "x.png");
                const auto png = job.temp_dir / ("text-" + file_key(png_args) + ".png");
                keep.insert(png.filename().string());
                if (!fs::exists(png)) {
                    const auto make_png = [&] {
                        return process_.run(location_text_args(ctx.config.tools, *seg.location_text, text_style, png),
                                            ProcessOptions::with_timeout(std::chrono::seconds(60)));
                    };
                    auto made = make_png();
                    if ((!made || made->exit_code != 0) && !own_font && !text_style.font.empty()) {
                        ctx.log.debug("Font {} tidak tersedia; dicoba dengan font bawaan ImageMagick", text_style.font);
                        text_style.font.clear();  // the default font is missing: let ImageMagick choose
                        made = make_png();
                    }
                    if (!made || made->exit_code != 0) {
                        if (made) {
                            ctx.log.debug("magick: {}", made->err);
                        }
                        magick_failed = true;
                        warnings.emplace_back(
                            "Teks lokasi tidak bisa dibuat dengan ImageMagick (magick); video "
                            "dirender tanpa teks lokasi. Jalankan travelcut doctor.");
                        ctx.log.warn("{}", warnings.back());
                    }
                }
                if (!magick_failed) {
                    const double from = source.duration_s > kTextStart + kMinTextTime + kTextEndGap ? kTextStart : 0.0;
                    const double to = std::min(source.duration_s - (from > 0.0 ? kTextEndGap : 0.0),
                                               from + job.style.location_text.duration_s);
                    overlay = TextOverlay{png, from, to};
                    // Record where the text lands in the finished video (safe-area check).
                    const auto [png_width, png_height] = png_size(png).value_or(std::pair{0, 0});
                    const double at =
                        index <= job.timeline.segments.size() ? job.timeline.segments[index - 1].start_s : 0.0;
                    overlays.push_back(
                        {"teks_lokasi", *seg.location_text, at + from, at + to, overlay_margin_x(settings),
                         overlay_bottom_y(settings) - png_height, png_width, png_height,
                         std::max(1,
                                  static_cast<int>(std::lround(png_height / (text_style.point_size * kLineHeight))))});
                }
            }
            auto args = segment_args(ctx.config.tools, settings, source, overlay, "x.mkv");
            const auto file = job.temp_dir / std::format("seg-{:03}-{}.mkv", index, file_key(args));
            keep.insert(file.filename().string());
            section_files[si].push_back(file.filename().string());
            const double base = done;
            if (!fs::exists(file)) {
                ctx.report(name(), kSegmentsShare * base / total,
                           std::format("Memotong segmen {}/{}", index, job.timeline.segments.size()));
                auto made = produce(
                    ffmpeg, args, file, source.duration_s,
                    [&](double p) {
                        ctx.report(name(), kSegmentsShare * (base + source.duration_s * p / kFull) / total,
                                   std::format("Memotong segmen {}/{}", index, job.timeline.segments.size()));
                    },
                    ctx.stop, "memotong segmen " + seg.id);
                if (!made) {
                    return tl::unexpected(made.error());
                }
            }
            done += source.duration_s;
        }
    }

    // ---- sections: segments joined without re-encoding
    ctx.report(name(), kSegmentsShare, "Menggabungkan segmen per bagian");
    FinalInputs final_in;
    final_in.transition_s = job.timeline.transition_s;
    final_in.end_screen_s = job.inputs.format.end_screen_s;
    final_in.end_screen_image = job.brand.end_screen;
    final_in.end_screen_video = job.brand.outro;
    if (job.brand.intro || job.brand.logo) {
        if (job.timeline.sections.size() < 2) {
            warnings.emplace_back(
                "Logo channel tidak dipasang: rencana edit hanya punya satu bagian, jadi tidak ada "
                "tempat sesudah hook.");
            ctx.log.warn("{}", warnings.back());
        } else {
            BrandLogo logo{job.brand.intro ? *job.brand.intro : *job.brand.logo, job.brand.intro.has_value(),
                           job.timeline.sections[1].start_s, kLogoSeconds};
            if (logo.animated) {
                auto probed = ffmpeg.probe(logo.file, ctx.stop);
                logo.length_s = probed && probed->duration_s > 0.0 ? std::min(probed->duration_s, kIntroMaxSeconds)
                                                                   : kIntroMaxSeconds;
            }
            final_in.logo = logo;
            int x = 0;
            int y = 0;
            int w = settings.width;
            int h = settings.height;
            if (!logo.animated) {
                const auto [pw, ph] = png_size(logo.file).value_or(std::pair{1, 1});
                w = logo_width(settings);
                h = static_cast<int>(std::lround(static_cast<double>(w) * ph / std::max(1, pw)));
                x = settings.width - w - logo_margin(settings);
                y = logo_margin(settings);
            }
            overlays.push_back(
                {"logo", logo.file.filename().string(), logo.at_s, logo.at_s + logo.length_s, x, y, w, h, 1});
        }
    }
    for (std::size_t si = 0; si < section_files.size(); ++si) {
        const auto list = job.temp_dir / std::format("section-{:02}.txt", si + 1);
        if (auto w = write_text(list, concat_list(section_files[si])); !w) {
            return tl::unexpected(w.error());
        }
        const auto file = job.temp_dir / std::format("section-{:02}.mkv", si + 1);
        auto joined = produce(ffmpeg, concat_args(ctx.config.tools, list, "x.mkv"), file, 0.0, {}, ctx.stop,
                              "menggabungkan bagian " + job.plan.sections[si].id);
        if (!joined) {
            return tl::unexpected(joined.error());
        }
        final_in.sections.push_back(file);
        const auto& s = job.timeline.sections[si];
        final_in.section_lengths.push_back(s.end_s - s.start_s);
    }

    // ---- music
    models::MusicLibrary library;
    if (auto loaded = load_document<models::MusicLibrary>(ctx.paths.music_library_file())) {
        library = std::move(*loaded);
    }
    models::MusicPlan usable_music = job.music;
    usable_music.cues.clear();
    std::vector<fs::path> track_files;
    for (const auto& cue : job.music.cues) {
        const auto t = std::ranges::find_if(library.tracks, [&](const auto& x) { return x.id == cue.track_id; });
        const auto file = t == library.tracks.end() ? fs::path() : track_path(ctx.paths, *t);
        if (t == library.tracks.end() || !fs::is_regular_file(file, ec)) {
            warnings.push_back("Lagu \"" + cue.track_id + "\" untuk bagian " + cue.section_id +
                               " tidak ditemukan; bagian itu tanpa musik.");
            ctx.log.warn("{}", warnings.back());
            continue;
        }
        if (const auto license = check_license(ctx.paths, *t); !license.complete()) {
            warnings.push_back("Lisensi lagu \"" + t->title + "\" belum lengkap; bagian " + cue.section_id +
                               " dirender tanpa musik. Lengkapi di Bank Musik lalu render ulang.");
            ctx.log.warn("{}", warnings.back());
            continue;
        }
        usable_music.cues.push_back(cue);
        track_files.push_back(file);
    }
    final_in.music = music_spans(usable_music, job.timeline.sections, track_files);

    // ---- subtitles (always as .srt next to the video; burned in on request)
    std::optional<std::string> srt_rel;
    if (job.transcript) {
        SubtitleOptions sub_options;
        sub_options.max_chars_per_line = job.style.subtitles.max_chars_per_line;
        sub_options.max_lines = job.style.subtitles.max_lines;
        const auto cues = timeline_cues(job.plan, job.timeline, *job.transcript, sub_options);
        if (!cues.empty()) {
            if (auto w = write_text(job.srt, to_srt(cues)); !w) {
                return tl::unexpected(w.error());
            }
            srt_rel = fs::relative(job.srt, project_dir).generic_string();
            if (job.burn) {
                if (auto w = write_text(job.temp_dir / "subtitles.srt", to_srt(cues)); !w) {
                    return tl::unexpected(w.error());
                }
                final_in.subtitles_file = "subtitles.srt";
            }
        }
    }

    // ---- final picture and mix
    const double length = job.timeline.duration_s;
    const auto timeline_file = job.temp_dir / "timeline.mkv";
    const double final_base = kSegmentsShare + kSectionsShare;
    ctx.report(name(), final_base, "Menyusun video akhir");
    auto mixed = produce(
        ffmpeg, final_args(ctx.config.tools, final_in, settings, "x.mkv"), timeline_file, length,
        [&](double p) { ctx.report(name(), final_base + kFinalShare * p / kFull, "Menyusun video akhir"); }, ctx.stop,
        "menyusun video akhir", job.temp_dir);
    if (!mixed) {
        return tl::unexpected(mixed.error());
    }

    // ---- loudness, two passes
    const double measure_base = final_base + kFinalShare;
    ctx.report(name(), measure_base, "Mengukur loudness");
    auto measured_log = ffmpeg.run_capture(
        loudnorm_measure_args(ctx.config.tools, timeline_file), length,
        [&](double p) { ctx.report(name(), measure_base + kMeasureShare * p / kFull, "Mengukur loudness"); }, ctx.stop,
        "mengukur loudness");
    if (!measured_log) {
        return tl::unexpected(measured_log.error());
    }
    auto measured = parse_loudnorm(*measured_log);
    if (!measured) {
        return tl::unexpected(measured.error());
    }
    const double apply_base = measure_base + kMeasureShare;
    ctx.report(name(), apply_base, "Menyamakan loudness ke -14 LUFS");
    auto applied = produce(
        ffmpeg, loudnorm_apply_args(ctx.config.tools, timeline_file, *measured, length, "x.mp4"), job.output, length,
        [&](double p) {
            ctx.report(name(), apply_base + (kFull - apply_base) * p / kFull, "Menyamakan loudness ke -14 LUFS");
        },
        ctx.stop, "menyamakan loudness");
    if (!applied) {
        return tl::unexpected(applied.error());
    }

    // ---- record the result
    models::RenderInfo info;
    info.format = job.inputs.output;
    info.preview = options_.preview;
    info.output = fs::relative(job.output, project_dir).generic_string();
    info.subtitles = srt_rel;
    info.subtitles_burned = final_in.subtitles_file.has_value();
    info.duration_s = length;
    if (auto probed = ffmpeg.probe(job.output, ctx.stop)) {
        info.duration_s = probed->duration_s;
    }
    info.width = settings.width;
    info.height = settings.height;
    info.fps = settings.fps;
    info.encoder = encoder_name(*encoder);
    info.plan_hash = plan_fingerprint(job.plan);
    info.input_hash = job.hash;
    info.rendered_at = now_iso8601_utc();
    info.sections = job.timeline.sections;
    info.segments = job.timeline.segments;
    if (auto out = parse_loudnorm(*applied); out && out->output_i && std::isfinite(*out->output_i)) {
        info.loudness = models::Loudness{*out->output_i, out->output_tp.value_or(0.0), out->output_lra.value_or(0.0)};
    }
    info.end_screen_s = length > final_in.end_screen_s ? final_in.end_screen_s : 0.0;
    info.overlays = overlays;
    info.warnings = warnings;
    if (auto saved = save_document(job.info_file, info); !saved) {
        return tl::unexpected(saved.error());
    }

    // ---- tidy the temp folder: keep segments for a quick re-render, drop the rest
    for (const auto& entry : fs::directory_iterator(job.temp_dir, ec)) {
        const auto file = entry.path().filename().string();
        if (!keep.contains(file)) {
            fs::remove_all(entry.path(), ec);
        }
    }
    ctx.report(name(), kFull,
               std::format("Selesai: {} ({})", info.output,
                           info.loudness ? std::format("{:.1f} LUFS", info.loudness->integrated_lufs)
                                         : std::string("tanpa suara")));
    return {};
}

}  // namespace tc
