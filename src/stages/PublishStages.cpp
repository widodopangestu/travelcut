#include "stages/PublishStages.hpp"

#include <format>

#include <opencv2/imgcodecs.hpp>

#include "core/Brand.hpp"
#include "core/Config.hpp"
#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "core/MusicCatalog.hpp"
#include "core/StoryInput.hpp"
#include "core/ThumbnailPicker.hpp"
#include "core/ThumbnailReadability.hpp"
#include "core/YoutubeText.hpp"
#include "services/Magick.hpp"
#include "stages/MusicStage.hpp"
#include "stages/PlanStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kFull = 100.0;
constexpr int kAccentBarPx = 24;  // the bar of the bottom-left layout (18 px) plus JPEG bleed
constexpr std::uintmax_t kMaxThumbnailBytes = std::uintmax_t{2} * 1024U * 1024U;  // YouTube's limit

template <class T>
fs::path doc_file(const StageContext& ctx) {
    return ctx.paths.project_file(ctx.project, models::DocumentTraits<T>::file_name);
}

std::string theme_text(models::Theme theme) {
    return nlohmann::json(theme).get<std::string>();
}

std::string title_patterns_text(const VideoFormat& format) {
    if (format.title_patterns.empty()) {
        return "(bebas)";
    }
    std::string out;
    for (const auto& p : format.title_patterns) {
        out += (out.empty() ? "" : " | ") + p;
    }
    return out;
}

std::string places_text(const std::vector<std::string>& places) {
    std::string out;
    for (const auto& p : places) {
        out += (out.empty() ? "" : ", ") + p;
    }
    return out.empty() ? "(tidak ada; jangan menyebut nama tempat)" : out;
}

std::string summaries_of(const StageContext& ctx, const PlanInputs& in) {
    auto summaries = load_document<models::ClipSummaryList>(doc_file<models::ClipSummaryList>(ctx));
    if (!summaries) {
        return "(tidak ada)\n";
    }
    // Only clips that are in the video.
    return summaries_text(*summaries, in.clips);
}

// The plan's chapters, with times when a render exists.
std::string chapters_text(const models::EditPlan& plan, const models::RenderInfo* render) {
    std::string out;
    for (std::size_t i = 0; i < plan.sections.size(); ++i) {
        const auto& s = plan.sections[i];
        const std::string when = render != nullptr && i < render->sections.size()
                                     ? chapter_timestamp(render->sections[i].start_s) + " "
                                     : "";
        out += "- " + when + (s.chapter_title.empty() ? s.title : s.chapter_title) + " (" + s.title + ")\n";
    }
    return out;
}

// The final render if it matches the plan, otherwise the preview.
std::optional<models::RenderInfo> matching_render(const StageContext& ctx, const PlanInputs& in,
                                                  const std::string& plan_hash) {
    for (const bool preview : {false, true}) {
        auto info = load_document<models::RenderInfo>(
            ctx.paths.project_file(ctx.project, models::render_info_file(in.output, preview)));
        if (info && info->plan_hash == plan_hash) {
            return std::move(*info);
        }
    }
    return std::nullopt;
}

}  // namespace

// ------------------------------------------------------------------ thumbnail

bool ThumbnailStage::is_complete(const StageContext& ctx) const {
    auto in = load_plan_inputs(ctx.paths, ctx.project, format_);
    if (!in) {
        return false;
    }
    auto plan = check_plan_file(ctx.paths, *in);
    auto set = load_document<models::ThumbnailSet>(doc_file<models::ThumbnailSet>(ctx));
    if (!plan || !set || set->format != in->output || set->plan_hash != plan_fingerprint(plan->plan) ||
        set->items.empty()) {
        return false;
    }
    std::error_code ec;
    return std::ranges::all_of(set->items, [&](const auto& t) {
        return fs::is_regular_file(ctx.paths.project_dir(ctx.project) / t.file, ec);
    });
}

Result<void> ThumbnailStage::run(StageContext& ctx) {
    auto in = load_plan_inputs(ctx.paths, ctx.project, format_);
    if (!in) {
        return tl::unexpected(in.error());
    }
    auto check = load_valid_plan(ctx.paths, *in);
    if (!check) {
        return tl::unexpected(check.error());
    }
    const auto& plan = check->plan;
    const auto plan_hash = plan_fingerprint(plan);
    auto style = load_style(ctx.paths.style_file());
    if (!style) {
        return tl::unexpected(style.error());
    }
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    const auto temp = project_dir / "tmp";
    std::error_code ec;
    fs::create_directories(temp, ec);
    fs::create_directories(project_dir / "output", ec);

    // 1. Frames
    const auto frames = pick_thumbnail_frames(plan, in->scenes ? &*in->scenes : nullptr);
    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    std::vector<fs::path> frame_files;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        ctx.report(name(), 10.0 * static_cast<double>(i), std::format("Mengambil frame {}/{}", i + 1, frames.size()));
        const auto clip =
            std::ranges::find_if(in->clips.clips, [&](const auto& c) { return c.id == frames[i].clip_id; });
        const auto file = temp / std::format("thumb-frame-{}.png", i + 1);
        auto made = ffmpeg.run(keyframe_args(ctx.config.tools, clip->source_path, frames[i].time_s, file), 1.0, {},
                               ctx.stop, "mengambil frame thumbnail");
        if (!made) {
            return tl::unexpected(made.error());
        }
        frame_files.push_back(file);
    }

    // 2. Texts
    ctx.report(name(), 35.0, "Menyusun teks thumbnail");  // NOLINT(readability-magic-numbers)
    auto provider = llm_("thumbnail_text");
    if (!provider) {
        return tl::unexpected(provider.error());
    }
    const auto render = matching_render(ctx, *in, plan_hash);
    auto request = build_llm_request("thumbnail_text", "thumbnail_text",
                                     {{"tone", style->tone},
                                      {"max_words", std::to_string(style->thumbnail.max_words)},
                                      {"theme", theme_text(in->project.theme)},
                                      {"format", in->format.name},
                                      {"places", places_text(in->places)},
                                      {"chapters", chapters_text(plan, render ? &*render : nullptr)},
                                      {"summaries", summaries_of(ctx, *in)}});
    if (!request) {
        return tl::unexpected(request.error());
    }
    request->scope = in->output;
    auto answer = request_json(**provider, *request, ctx.stop);
    if (!answer) {
        return tl::unexpected(answer.error());
    }
    std::vector<std::string> texts;
    for (const auto& t : answer->value.at("texts")) {
        texts.push_back(upper_ascii(limit_words(t.get<std::string>(), style->thumbnail.max_words)));
    }

    // 3. Images
    models::ThumbnailSet set;
    set.format = in->output;
    set.plan_hash = plan_hash;
    set.generated_by = answer->generated_by;
    const auto brand = scan_brand(ctx.paths.brand_dir());
    const auto title_font = resolve_font(brand, style->fonts.title, "judul");
    if (!title_font.warning.empty()) {
        set.warnings.push_back(title_font.warning);
        ctx.log.warn("{}", title_font.warning);
    }
    const bool own_font = !title_font.path.empty();
    ThumbnailStyle look{own_font ? title_font.path : default_text_font(),
                        style->colors.text.empty() ? "#FFFFFF" : style->colors.text,
                        style->colors.accent.empty() ? "#FFC107" : style->colors.accent,
                        style->colors.primary.empty() ? "#1E88E5" : style->colors.primary, brand.logo};
    set.brand = models::BrandUse{title_font.name, brand.logo.has_value()};
    const std::array layouts = {ThumbnailLayout::BottomLeft, ThumbnailLayout::TopLeft, ThumbnailLayout::RightBox};
    for (std::size_t i = 0; i < layouts.size() && !frame_files.empty(); ++i) {
        ctx.report(name(), 50.0 + 15.0 * static_cast<double>(i),  // NOLINT(readability-magic-numbers)
                   std::format("Membuat thumbnail {}/{}", i + 1, layouts.size()));
        const auto layout = layouts.at(i);
        const auto& frame = frames[i % frames.size()];
        const auto rel = fs::path("output") / std::format("{}.{}.thumb-{}.jpg", ctx.project, in->output, i + 1);
        const auto& text = texts[i % texts.size()];
        const auto make = [&] {
            return process_.run(thumbnail_args(ctx.config.tools, frame_files[i % frame_files.size()], text, layout,
                                               look, project_dir / rel),
                                ProcessOptions::with_timeout(std::chrono::seconds(120)));
        };
        auto made = make();
        if ((!made || made->exit_code != 0) && !own_font && !look.font.empty()) {
            look.font.clear();  // the default font is not installed: let ImageMagick choose
            made = make();
        }
        if (!made) {
            return make_error(made.error().code,
                              "ImageMagick (magick) tidak bisa dijalankan untuk membuat thumbnail. Jalankan "
                              "travelcut doctor.",
                              made.error().detail);
        }
        if (made->exit_code != 0) {
            return make_error(ErrorCode::Process,
                              "ImageMagick gagal membuat thumbnail. Jalankan ulang dengan --verbose dan lihat log.",
                              made->err);
        }
        // Where the text ended up, for the readability check of travelcut check.
        std::optional<models::Box> text_box;
        const auto base_jpg = temp / std::format("thumb-base-{}.jpg", i + 1);
        if (auto base =
                process_.run(thumbnail_base_args(ctx.config.tools, frame_files[i % frame_files.size()], base_jpg),
                             ProcessOptions::with_timeout(std::chrono::seconds(120)));
            base && base->exit_code == 0) {
            const auto bar =
                layout == ThumbnailLayout::BottomLeft ? std::optional<int>(kThumbHeight - kAccentBarPx) : std::nullopt;
            text_box = changed_box(cv::imread(base_jpg.string()), cv::imread((project_dir / rel).string()), bar);
        }
        fs::remove(base_jpg, ec);
        if (fs::file_size(project_dir / rel, ec) > kMaxThumbnailBytes) {
            set.warnings.push_back(rel.generic_string() + " lebih besar dari 2 MB; YouTube menolak file sebesar itu.");
        }
        set.items.push_back({rel.generic_string(), frame.clip_id, frame.time_s, text, layout_name(layout), text_box});
    }
    for (const auto& f : frame_files) {
        fs::remove(f, ec);
    }
    if (auto saved = save_document(doc_file<models::ThumbnailSet>(ctx), set); !saved) {
        return tl::unexpected(saved.error());
    }
    ctx.report(name(), kFull, std::format("{} thumbnail siap", set.items.size()));
    return {};
}

// ------------------------------------------------------------------ metadata

bool MetadataStage::is_complete(const StageContext& ctx) const {
    auto in = load_plan_inputs(ctx.paths, ctx.project, format_);
    if (!in) {
        return false;
    }
    auto plan = check_plan_file(ctx.paths, *in);
    auto meta = load_document<models::YoutubeMetadata>(doc_file<models::YoutubeMetadata>(ctx));
    return plan && meta && meta->format == in->output && meta->plan_hash == plan_fingerprint(plan->plan);
}

Result<void> MetadataStage::run(StageContext& ctx) {
    auto in = load_plan_inputs(ctx.paths, ctx.project, format_);
    if (!in) {
        return tl::unexpected(in.error());
    }
    auto check = load_valid_plan(ctx.paths, *in);
    if (!check) {
        return tl::unexpected(check.error());
    }
    const auto& plan = check->plan;
    const auto plan_hash = plan_fingerprint(plan);
    const auto render = matching_render(ctx, *in, plan_hash);
    if (!render) {
        return make_error(ErrorCode::NotFound,
                          "Chapter diambil dari video hasil render, tetapi render untuk rencana "
                          "edit ini belum ada. Jalankan dulu: travelcut render " +
                              ctx.project + " --preview");
    }
    auto style = load_style(ctx.paths.style_file());
    if (!style) {
        return tl::unexpected(style.error());
    }

    ctx.report(name(), 10.0, "Menyusun judul dan deskripsi");  // NOLINT(readability-magic-numbers)
    auto provider = llm_("youtube_metadata");
    if (!provider) {
        return tl::unexpected(provider.error());
    }
    auto request = build_llm_request(
        "youtube_metadata", "youtube_metadata",
        {{"tone", style->tone},
         {"channel", style->channel_name.empty() ? std::string("(belum diisi)") : style->channel_name},
         {"theme", theme_text(in->project.theme)},
         {"format", in->format.name},
         {"duration", chapter_timestamp(render->duration_s)},
         {"title_patterns", title_patterns_text(in->format)},
         {"places", places_text(in->places)},
         {"chapters", chapters_text(plan, &*render)},
         {"summaries", summaries_of(ctx, *in)}});
    if (!request) {
        return tl::unexpected(request.error());
    }
    request->scope = in->output;
    auto answer = request_json(**provider, *request, ctx.stop);
    if (!answer) {
        return tl::unexpected(answer.error());
    }

    models::YoutubeMetadata meta;
    meta.format = in->output;
    meta.plan_hash = plan_hash;
    meta.generated_by = answer->generated_by;
    for (const auto& t : answer->value.at("titles")) {
        auto title = youtube_safe(t.get<std::string>());
        if (utf8_length(title) > kMaxTitleChars) {
            title = title.substr(0, kMaxTitleChars);
        }
        meta.titles.push_back(title);
    }
    std::vector<std::string> raw_tags;
    for (const auto& t : answer->value.at("tags")) {
        raw_tags.push_back(t.get<std::string>());
    }
    meta.tags = clean_tags(raw_tags);
    auto chapters = make_chapters(*render);
    meta.chapters = chapters.chapters;
    meta.warnings = chapters.warnings;
    if (render->preview) {
        meta.warnings.emplace_back(
            "Chapter diambil dari render preview; waktunya sama dengan render akhir selama "
            "rencana edit tidak berubah.");
    }

    models::MusicLibrary library;
    if (auto loaded = load_document<models::MusicLibrary>(ctx.paths.music_library_file())) {
        library = std::move(*loaded);
    }
    if (auto music = load_document<models::MusicPlan>(doc_file<models::MusicPlan>(ctx))) {
        meta.music_credits = music_credits(*music, library);
        for (const auto& cue : music->cues) {
            const auto t = std::ranges::find_if(library.tracks, [&](const auto& x) { return x.id == cue.track_id; });
            if (t != library.tracks.end() && !check_license(ctx.paths, *t).complete()) {
                meta.warnings.push_back("Lisensi lagu \"" + t->title +
                                        "\" belum lengkap; lengkapi di Bank Musik agar kreditnya benar.");
                break;
            }
        }
    }
    meta.description = assemble_description(answer->value.at("description").get<std::string>(), meta.chapters,
                                            meta.music_credits, style->channel_name);

    if (auto saved = save_document(doc_file<models::YoutubeMetadata>(ctx), meta); !saved) {
        return tl::unexpected(saved.error());
    }
    const auto txt = ctx.paths.project_dir(ctx.project) / "youtube.txt";
    if (auto written = write_text_file_atomic(txt, youtube_text_file(meta)); !written) {
        return tl::unexpected(written.error());
    }
    for (const auto& w : meta.warnings) {
        ctx.log.warn("{}", w);
    }
    ctx.report(name(), kFull, "Judul, deskripsi, tag, dan chapter siap di youtube.txt");
    return {};
}

}  // namespace tc
