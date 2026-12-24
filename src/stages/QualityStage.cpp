#include "stages/QualityStage.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include <opencv2/imgcodecs.hpp>

#include "core/Brand.hpp"
#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "core/MusicCatalog.hpp"
#include "core/ProjectStore.hpp"
#include "core/QualityChecker.hpp"
#include "core/ThumbnailReadability.hpp"
#include "core/TimeUtil.hpp"
#include "services/QualityProbe.hpp"
#include "services/RenderArgs.hpp"
#include "stages/PlanStage.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kThumbLinePx = 130.0;  // one line of thumbnail text at 1280x720
constexpr double kFull = 100.0;

template <class T>
fs::path doc_file(const Paths& paths, const std::string& project) {
    return paths.project_file(project, models::DocumentTraits<T>::file_name);
}

template <class T>
std::optional<T> load_optional(const fs::path& file) {
    auto doc = load_document<T>(file);
    if (!doc) {
        return std::nullopt;
    }
    return std::move(*doc);
}

fs::file_time_type mtime(const fs::path& file) {
    std::error_code ec;
    const auto t = fs::last_write_time(file, ec);
    return ec ? fs::file_time_type::min() : t;
}

}  // namespace

bool quality_report_current(const Paths& paths, const std::string& project, const std::string& format, bool preview) {
    auto owner = load_project(paths, project);
    if (!owner) {
        return false;
    }
    const auto report_file = paths.project_file(
        project,
        models::output_file_name(models::DocumentTraits<models::QualityReport>::file_name, format, owner->format));
    auto report = load_document<models::QualityReport>(report_file);
    auto render =
        load_document<models::RenderInfo>(paths.project_file(project, models::render_info_file(format, preview)));
    if (!report || !render || report->format != format || report->preview != preview ||
        report->rendered_at != render->rendered_at) {
        return false;
    }
    const auto checked = mtime(report_file);
    const std::array inputs = {doc_file<models::YoutubeMetadata>(paths, project),
                               doc_file<models::ThumbnailSet>(paths, project),
                               paths.music_library_file(),
                               paths.quality_file(),
                               paths.safe_zones_file(),
                               paths.glossary_file()};
    return std::ranges::all_of(inputs, [&](const fs::path& input) { return mtime(input) <= checked; });
}

bool QualityStage::is_complete(const StageContext& ctx) const {
    auto in = load_plan_inputs(ctx.paths, ctx.project, options_.format);
    return in && quality_report_current(ctx.paths, ctx.project, in->output, options_.preview);
}

Result<void> QualityStage::run(StageContext& ctx) {
    auto in = load_plan_inputs(ctx.paths, ctx.project, options_.format);
    if (!in) {
        return tl::unexpected(in.error());
    }
    const auto& format = in->format;
    const auto project_dir = ctx.paths.project_dir(ctx.project);
    auto render = load_document<models::RenderInfo>(
        ctx.paths.project_file(ctx.project, models::render_info_file(in->output, options_.preview)));
    if (!render) {
        return make_error(ErrorCode::NotFound, std::string("Video ") + (options_.preview ? "preview" : "akhir") +
                                                   " belum dirender. Jalankan dulu: travelcut render " + ctx.project +
                                                   (options_.preview ? " --preview" : ""));
    }
    const auto video = project_dir / render->output;
    std::error_code ec;
    if (!fs::is_regular_file(video, ec)) {
        return make_error(
            ErrorCode::NotFound,
            "File video " + video.string() + " tidak ditemukan. Render ulang dengan travelcut render " + ctx.project);
    }
    auto standard = load_quality_standard(ctx.paths.quality_file(), format.id);
    if (!standard) {
        return tl::unexpected(standard.error());
    }
    auto zones = load_safe_zones(ctx.paths.safe_zones_file());
    if (!zones) {
        return tl::unexpected(zones.error());
    }

    // ---- the file itself
    ctx.report(name(), 0.0, "Membaca video");
    FFmpegRunner ffmpeg(process_, ctx.config.tools);
    auto probe = ffmpeg.probe(video, ctx.stop);
    if (!probe) {
        return tl::unexpected(probe.error());
    }
    QualityInputs q;
    q.render = &*render;
    q.format = &format;
    q.file = {probe->display_width(), probe->display_height(), probe->fps, probe->has_audio,
              probe->latitude.has_value() || probe->longitude.has_value()};
    auto log = ffmpeg.run_capture(
        quality_probe_args(ctx.config.tools, video, *standard, probe->has_audio), probe->duration_s,
        [&](double p) { ctx.report(name(), p * 0.9, "Mengukur suara dan gambar"); }, ctx.stop,  // NOLINT
        "memeriksa kualitas video");
    if (!log) {
        return tl::unexpected(log.error());
    }
    q.media = parse_quality_log(*log, probe->duration_s);
    const auto expected = render_settings(format.aspect, render->preview, VideoEncoder::X264, in->project.theme);
    q.expected_width = expected.width;
    q.expected_height = expected.height;
    q.expected_fps = expected.fps;

    // ---- project files
    ctx.report(name(), 90.0, "Memeriksa subtitle, judul, dan thumbnail");  // NOLINT(readability-magic-numbers)
    const auto plan =
        load_optional<models::EditPlan>(ctx.paths.project_file(ctx.project, models::edit_plan_file(in->output)));
    q.plan = plan ? &*plan : nullptr;
    const auto brand = scan_brand(ctx.paths.brand_dir());
    q.brand_logo = brand.logo.has_value() || brand.intro.has_value();
    q.clips = &in->clips;
    const auto& transcript = in->transcript;
    q.transcript = transcript.has_value() ? &transcript.value() : nullptr;
    if (const auto& subtitles = render->subtitles; subtitles.has_value()) {
        if (auto text = read_text_file(project_dir / subtitles.value())) {
            q.srt = std::move(*text);
        }
    }
    auto youtube = load_optional<models::YoutubeMetadata>(doc_file<models::YoutubeMetadata>(ctx.paths, ctx.project));
    if (youtube && youtube->format == in->output) {
        q.youtube = &*youtube;
    }
    auto thumbnails = load_optional<models::ThumbnailSet>(doc_file<models::ThumbnailSet>(ctx.paths, ctx.project));
    if (thumbnails && thumbnails->format == in->output) {
        q.thumbnails = &*thumbnails;
        for (const auto& t : thumbnails->items) {
            ThumbnailFacts f;
            f.file = t.file;
            f.text = t.text;
            const auto path = project_dir / t.file;
            f.exists = fs::is_regular_file(path, ec);
            if (f.exists) {
                f.bytes = fs::file_size(path, ec);
                const cv::Mat image = cv::imread(path.string());
                f.width = image.cols;
                f.height = image.rows;
                if (t.text_box && !image.empty()) {
                    const int lines = std::max(1, static_cast<int>(std::lround(t.text_box->height / kThumbLinePx)));
                    const auto r = measure_readability(image, *t.text_box, standard->thumbnail.small_width, lines);
                    f.contrast = r.contrast;
                    f.text_height = r.text_height;
                }
            }
            q.thumbnail_facts.push_back(std::move(f));
        }
    }
    const auto music = load_optional<models::MusicPlan>(doc_file<models::MusicPlan>(ctx.paths, ctx.project));
    q.music = music ? &*music : nullptr;
    const auto library = load_optional<models::MusicLibrary>(ctx.paths.music_library_file());
    q.library = library ? &*library : nullptr;
    if (library) {
        for (const auto& t : library->tracks) {
            std::error_code proof_ec;
            q.proof_exists[t.id] = !t.proof_file.empty() &&
                                   std::filesystem::is_regular_file(music_file_path(ctx.paths, t.proof_file), proof_ec);
        }
    }
    q.places = in->places;
    if (const auto z = zones->find(format.aspect); z != zones->end()) {
        q.safe_zone = z->second;
    }
    q.standard = *standard;

    models::QualityReport report;
    report.created_at = now_iso8601_utc();
    report.render_path = render->output;
    report.format = in->output;
    report.preview = render->preview;
    report.rendered_at = render->rendered_at;
    report.findings = check_quality(q);
    if (auto saved =
            save_document(in->output_file(ctx.paths, models::DocumentTraits<models::QualityReport>::file_name), report);
        !saved) {
        return tl::unexpected(saved.error());
    }
    const auto c = count_findings(report.findings);
    ctx.log.info("Pemeriksa kualitas: {} hijau, {} kuning, {} merah, {} belum berlaku", c.green, c.yellow, c.red,
                 c.not_applicable);
    ctx.report(name(), kFull, std::format("{} hijau, {} kuning, {} merah", c.green, c.yellow, c.red));
    return {};
}

}  // namespace tc
