#include "services/RenderArgs.hpp"

#include "services/NarrationAudio.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kAspectTolerance = 0.02;  // smaller differences are cropped away
constexpr double kEdgeFade = 0.02;         // audio fade at every cut, against clicks
constexpr double kTextFade = 0.4;
constexpr int kBlurDivisor = 4;  // the background blur works on a quarter-size picture
constexpr double kOverlayMarginShare = 0.06;
constexpr double kOverlayBottomShare = 0.86;
constexpr double kVerticalMarginShare = 0.08;
constexpr double kVerticalBottomShare = 0.64;
constexpr double kEndScreenFade = 1.5;
constexpr double kLogoFade = 0.3;
constexpr double kEndScreenBlur = 18.0;
constexpr double kMusicFadeIn = 1.0;
constexpr double kMusicFadeOut = 2.0;
constexpr double kSidechainThreshold = 0.015;  // about -36 dBFS: speech is well above it
constexpr double kSpeechAboveThresholdDb = 20.0;
constexpr int kFullHdLong = 1920;
constexpr int kFullHdShort = 1080;
constexpr int kPreviewLong = 640;
constexpr int kPreviewShort = 360;
constexpr int kFps = 30;
constexpr int kSubtitleFontSize = 14;  // libass units (script height 288)

std::string num(double v) {
    auto s = std::format("{:.3f}", v);
    while (s.back() == '0') {
        s.pop_back();
    }
    if (s.back() == '.') {
        s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

// Quality per job: [intermediate][preview].
struct CodecChoice {
    const char* nvenc_cq;
    const char* x264_preset;
    const char* x264_crf;
};
constexpr CodecChoice kFinalCodec{"21", "medium", "20"};
constexpr CodecChoice kFinalPreviewCodec{"30", "veryfast", "28"};
constexpr CodecChoice kIntermediateCodec{"16", "veryfast", "16"};
constexpr CodecChoice kIntermediatePreviewCodec{"26", "ultrafast", "24"};

const CodecChoice& codec_choice(bool intermediate, bool preview) {
    if (intermediate) {
        return preview ? kIntermediatePreviewCodec : kIntermediateCodec;
    }
    return preview ? kFinalPreviewCodec : kFinalCodec;
}

void add_video_codec(std::vector<std::string>& args, const RenderSettings& s, bool intermediate) {
    const std::string gop = std::to_string(s.fps * 2);
    const auto& choice = codec_choice(intermediate, s.preview);
    if (s.encoder == VideoEncoder::Nvenc) {
        args.insert(args.end(), {"-c:v", "h264_nvenc", "-preset", s.preview ? "p1" : "p5", "-rc", "vbr", "-cq",
                                 choice.nvenc_cq, "-b:v", "0", "-profile:v", "high", "-pix_fmt", "yuv420p", "-g", gop});
        return;
    }
    const char* preset = choice.x264_preset;
    const char* crf = choice.x264_crf;
    args.insert(args.end(), {"-c:v", "libx264", "-preset", preset, "-crf", crf, "-profile:v", "high", "-pix_fmt",
                             "yuv420p", "-g", gop});
}

void add_no_metadata(std::vector<std::string>& args) {
    args.insert(args.end(),
                {"-map_metadata", "-1", "-map_metadata:s:v", "-1", "-map_metadata:s:a", "-1", "-map_chapters", "-1"});
}

double json_number(const nlohmann::json& j, const char* key) {
    const auto& v = j.at(key);
    if (v.is_number()) {
        return v.get<double>();
    }
    return std::strtod(v.get<std::string>().c_str(), nullptr);  // "-inf" for silence
}

}  // namespace

std::string color_preset_name(models::Theme theme) {
    switch (theme) {
    case models::Theme::Beach:
        return "pantai_cerah";
    case models::Theme::Mountain:
        return "gunung_sejuk";
    case models::Theme::Other:
        break;
    }
    return "";
}

std::string color_preset_filter(models::Theme theme) {
    switch (theme) {
    case models::Theme::Beach:
        return "eq=saturation=1.12:contrast=1.03:brightness=0.01,colorbalance=rm=0.03:bm=-0.02";
    case models::Theme::Mountain:
        return "eq=saturation=1.05:contrast=1.06,colorbalance=rm=-0.02:bm=0.03";
    case models::Theme::Other:
        break;
    }
    return "";
}

RenderSettings render_settings(std::string_view aspect, bool preview, VideoEncoder encoder, models::Theme theme) {
    RenderSettings s;
    const bool portrait = aspect == "9:16";
    const int long_side = preview ? kPreviewLong : kFullHdLong;
    const int short_side = preview ? kPreviewShort : kFullHdShort;
    s.width = portrait ? short_side : long_side;
    s.height = portrait ? long_side : short_side;
    s.fps = kFps;
    s.preview = preview;
    s.encoder = encoder;
    s.color_filter = color_preset_filter(theme);
    return s;
}

std::string encoder_name(VideoEncoder encoder) {
    return encoder == VideoEncoder::Nvenc ? "h264_nvenc" : "libx264";
}

std::vector<std::string> nvenc_probe_args(const ToolsConfig& tools) {
    return {tools.ffmpeg,
            "-hide_banner",
            "-nostdin",
            "-loglevel",
            "error",
            "-f",
            "lavfi",
            "-i",
            "color=c=black:s=256x144:r=30:d=0.2",
            "-c:v",
            "h264_nvenc",
            "-f",
            "null",
            "-"};
}

int overlay_margin_x(const RenderSettings& s) {
    return static_cast<int>(std::lround(s.width * (s.height > s.width ? kVerticalMarginShare : kOverlayMarginShare)));
}
int overlay_bottom_y(const RenderSettings& s) {
    return static_cast<int>(std::lround(s.height * (s.height > s.width ? kVerticalBottomShare : kOverlayBottomShare)));
}

int logo_width(const RenderSettings& settings) {
    return static_cast<int>(std::lround(settings.width * kLogoWidthShare / 2.0)) * 2;
}

int logo_margin(const RenderSettings& settings) {
    return static_cast<int>(std::lround(std::min(settings.width, settings.height) * kLogoMarginShare));
}

double final_length(const FinalInputs& in) {
    double total = 0.0;
    for (const auto l : in.section_lengths) {
        total += l;
    }
    if (in.sections.size() > 1 && in.transition_s > 0.0) {
        total -= in.transition_s * static_cast<double>(in.sections.size() - 1);
    }
    return total;
}

int scaled_width(const RenderSettings& settings, const SegmentSource& source) {
    if (source.height <= 0) {
        return settings.width;
    }
    const double w = static_cast<double>(source.width) * settings.height / source.height;
    return std::max(settings.width, static_cast<int>(std::lround(w / 2.0)) * 2);
}

std::vector<std::string> crop_frames_args(const ToolsConfig& tools, const SegmentSource& source, double fps,
                                          const std::filesystem::path& pattern) {
    return {tools.ffmpeg,
            "-hide_banner",
            "-nostdin",
            "-loglevel",
            "error",
            "-y",
            "-ss",
            num(source.start_s),
            "-t",
            num(source.duration_s),
            "-i",
            source.file.string(),
            "-an",
            "-vf",
            "fps=" + num(fps) + ",scale=320:-2",
            "-q:v",
            "5",
            pattern.string()};
}

std::string segment_filter(const RenderSettings& settings, const SegmentSource& source,
                           const std::optional<TextOverlay>& overlay) {
    const RenderSettings& s = settings;
    const SegmentSource& src = source;
    const std::string w = std::to_string(s.width);
    const std::string h = std::to_string(s.height);
    const std::string tail = std::string(",setsar=1") + (src.color_fix.empty() ? "" : "," + src.color_fix) +
                             (s.color_filter.empty() ? "" : "," + s.color_filter) + ",format=yuv420p";
    const std::string video_out = overlay ? "[base]" : "[v]";
    std::string g;
    const double src_ar = src.height > 0 ? static_cast<double>(src.width) / src.height : 0.0;
    const double dst_ar = static_cast<double>(s.width) / s.height;
    const std::string fps = "fps=" + std::to_string(s.fps);
    if (src_ar > 0.0 && std::abs(src_ar - dst_ar) / dst_ar <= kAspectTolerance) {
        g = "[0:v]" + fps + ",scale=" + w + ":" + h + ":force_original_aspect_ratio=increase,crop=" + w + ":" + h +
            tail + video_out;
    } else if (src.crop && src_ar > dst_ar) {
        const int sw = scaled_width(s, src);
        g = "[0:v]" + fps + ",scale=" + std::to_string(sw) + ":" + h + ",crop=" + w + ":" + h + ":x='" +
            crop_x_expression(*src.crop, sw, s.width) + "':y=0" + tail + video_out;
    } else {
        const std::string qw = std::to_string(s.width / kBlurDivisor);
        const std::string qh = std::to_string(s.height / kBlurDivisor);
        const std::string sigma = num(std::max(2.0, s.height / 135.0));
        g = "[0:v]" + fps + ",split=2[bg][fg];[bg]scale=" + qw + ":" + qh +
            ":force_original_aspect_ratio=increase,crop=" + qw + ":" + qh + ",gblur=sigma=" + sigma + ",scale=" + w +
            ":" + h + ",eq=brightness=-0.06[bgb];[fg]scale=" + w + ":" + h +
            ":force_original_aspect_ratio=decrease[fgs];[bgb][fgs]overlay=(W-w)/2:(H-h)/2" + tail + video_out;
    }
    if (overlay) {
        const double from = overlay->from_s;
        const double to = overlay->to_s;
        const double fade = std::min(kTextFade, (to - from) / 4.0);
        g += ";[1:v]format=rgba,fade=t=in:st=" + num(from) + ":d=" + num(fade) +
             ":alpha=1,fade=t=out:st=" + num(to - fade) + ":d=" + num(fade) + ":alpha=1[txt];[base][txt]overlay=" +
             (overlay->place == OverlayPlace::Center
                  ? std::string("x=(W-w)/2:y=(H-h)/2")
                  : "x=" + std::to_string(overlay_margin_x(s)) + ":y=" + std::to_string(overlay_bottom_y(s)) + "-h") +
             ":enable='between(t," + num(from) + "," + num(to) + ")'[v]";
    }
    const std::string d = num(src.duration_s);
    const std::string fade_out_at = num(std::max(0.0, src.duration_s - kEdgeFade));
    const std::string fmt =
        "aformat=sample_fmts=fltp:sample_rates=" + std::to_string(kAudioRate) + ":channel_layouts=stereo";
    const std::string edges =
        "afade=t=in:d=" + num(kEdgeFade) + ",afade=t=out:st=" + fade_out_at + ":d=" + num(kEdgeFade);
    const std::string clip_label = src.voice ? "[ca]" : "[a]";
    if (src.has_audio) {
        g += ";[0:a]" + fmt + ",apad,atrim=duration=" + d + ",asetpts=PTS-STARTPTS," +
             (src.voice ? "volume=" + num(kNarrationClipVolumeDb) + "dB" : edges) + clip_label;
    } else {
        g += ";anullsrc=r=" + std::to_string(kAudioRate) + ":cl=stereo,atrim=duration=" + d + "," + fmt + clip_label;
    }
    if (src.voice) {
        const int voice_input = overlay ? 2 : 1;
        g += ";[" + std::to_string(voice_input) + ":a]" + fmt + ",apad,atrim=duration=" + d +
             ",asetpts=PTS-STARTPTS[vo];[ca][vo]amix=inputs=2:duration=first:normalize=0," + edges + "[a]";
    }
    return g;
}

std::vector<std::string> segment_args(const ToolsConfig& tools, const RenderSettings& settings,
                                      const SegmentSource& source, const std::optional<TextOverlay>& overlay,
                                      const fs::path& output) {
    std::vector<std::string> args = {tools.ffmpeg, "-hide_banner", "-nostdin",          "-y", "-loglevel",
                                     "error",      "-ss",          num(source.start_s), "-i", source.file.string()};
    if (overlay) {
        args.insert(args.end(),
                    {"-loop", "1", "-framerate", std::to_string(settings.fps), "-i", overlay->png.string()});
    }
    if (source.voice) {
        args.insert(args.end(), {"-i", source.voice->string()});
    }
    args.insert(args.end(), {"-filter_complex", segment_filter(settings, source, overlay), "-map", "[v]", "-map", "[a]",
                             "-t", num(source.duration_s)});
    add_video_codec(args, settings, true);
    args.insert(args.end(), {"-c:a", "pcm_s16le"});
    add_no_metadata(args);
    args.insert(args.end(), {"-f", "matroska", "-progress", "pipe:1", "-nostats", output.string()});
    return args;
}

std::string concat_list(const std::vector<std::string>& file_names) {
    std::string out;
    for (const auto& name : file_names) {
        out += "file '" + name + "'\n";  // our own names: letters, digits, '-', '.'
    }
    return out;
}

std::vector<std::string> concat_args(const ToolsConfig& tools, const fs::path& list, const fs::path& output) {
    return {
        tools.ffmpeg, "-hide_banner", "-nostdin",     "-y",   "-loglevel", "error", "-f",   "concat",        "-safe",
        "0",          "-i",           list.string(),  "-map", "0",         "-c",    "copy", "-map_metadata", "-1",
        "-f",         "matroska",     output.string()};
}

std::vector<MusicSpan> music_spans(const models::MusicPlan& music, const std::vector<models::RenderedSection>& sections,
                                   const std::vector<fs::path>& track_files) {
    std::vector<MusicSpan> spans;
    for (std::size_t i = 0; i < music.cues.size() && i < track_files.size(); ++i) {
        const auto& cue = music.cues[i];
        const auto section = std::ranges::find_if(sections, [&](const auto& s) { return s.id == cue.section_id; });
        if (section == sections.end()) {
            continue;
        }
        const double length = section->end_s - section->start_s;
        if (!spans.empty()) {
            auto& last = spans.back();
            const bool same = last.file == track_files[i] &&
                              std::abs(last.offset_s + (section->start_s - last.at_s) - cue.start_offset_s) < 1.0;
            if (same) {
                last.length_s = section->end_s - last.at_s;
                continue;
            }
        }
        spans.push_back({track_files[i], cue.start_offset_s, section->start_s, length, cue.volume_db, cue.ducking_db});
    }
    return spans;
}

double ducking_ratio(double ducking_db) {
    // Speech sits about 20 dB above the threshold, so the music drops by 20 * (1 - 1/ratio) dB.
    constexpr double kMinRatio = 1.5;
    constexpr double kMaxRatio = 20.0;
    const double d = std::clamp(std::abs(ducking_db), 0.0, kSpeechAboveThresholdDb - 1.0);
    return std::clamp(1.0 / (1.0 - d / kSpeechAboveThresholdDb), kMinRatio, kMaxRatio);
}

std::string final_filter(const FinalInputs& in, const RenderSettings& settings) {
    const std::size_t n = in.sections.size();
    std::string g;
    std::string video = "[0:v]";
    std::string voice = "[0:a]";
    if (n > 1 && in.transition_s > 0.0) {
        double offset = 0.0;
        for (std::size_t i = 1; i < n; ++i) {
            offset += in.section_lengths[i - 1] - in.transition_s;
            const std::string vl = "[v" + std::to_string(i) + "]";
            const std::string al = "[a" + std::to_string(i) + "]";
            g += std::format("{}[{}:v]xfade=transition=fade:duration={}:offset={}{};", video, i, num(in.transition_s),
                             num(offset), vl);
            g += std::format("{}[{}:a]acrossfade=d={}:c1=tri:c2=tri{};", voice, i, num(in.transition_s), al);
            video = vl;
            voice = al;
        }
    } else if (n > 1) {
        for (std::size_t i = 0; i < n; ++i) {
            g += "[" + std::to_string(i) + ":v][" + std::to_string(i) + ":a]";
        }
        g += "concat=n=" + std::to_string(n) + ":v=1:a=1[vcat][acat];";
        video = "[vcat]";
        voice = "[acat]";
    }
    const double length = final_length(in);
    const bool end_screen = in.end_screen_s > 0.0 && length > in.end_screen_s;
    const bool end_screen_input = end_screen && (in.end_screen_video || in.end_screen_image);
    if (in.logo && in.logo->length_s > 0.0) {
        const auto index = in.sections.size() + in.music.size() + (end_screen_input ? 1 : 0);
        const auto& l = *in.logo;
        const double fade = std::min(kLogoFade, l.length_s / 4.0);
        if (l.animated) {
            g += std::format(
                "[{}:v]fps={},scale={}:{}:force_original_aspect_ratio=decrease,format=yuva420p,trim=duration={},"
                "setpts=PTS-STARTPTS+{}/TB[logo];{}[logo]overlay=x=(W-w)/2:y=(H-h)/2:eof_action=pass[lg];",
                index, settings.fps, settings.width, settings.height, num(l.length_s), num(l.at_s), video);
        } else {
            g += std::format(
                "[{}:v]scale={}:-2,format=rgba,fade=t=in:st={}:d={}:alpha=1,fade=t=out:st={}:d={}:alpha=1[logo];"
                "{}[logo]overlay=x=W-w-{}:y={}:enable='between(t,{},{})'[lg];",
                index, logo_width(settings), num(l.at_s), num(fade), num(l.at_s + l.length_s - fade), num(fade), video,
                logo_margin(settings), logo_margin(settings), num(l.at_s), num(l.at_s + l.length_s));
        }
        video = "[lg]";
    }
    if (end_screen) {
        const std::string at = num(length - in.end_screen_s);
        const std::string fade = "format=yuva420p,fade=t=in:st=" + at + ":d=" + num(kEndScreenFade) + ":alpha=1";
        if (in.end_screen_video) {
            const auto index = in.sections.size() + in.music.size();
            g += std::format(
                "[{}:v]fps={},scale={}:{}:force_original_aspect_ratio=increase,crop={}:{},setsar=1,trim=duration={},"
                "setpts=PTS-STARTPTS+{}/TB,{}[esb];",
                index, settings.fps, settings.width, settings.height, settings.width, settings.height,
                num(in.end_screen_s), at, fade);
            g += video + "[esb]overlay=eof_action=pass[es];";
        } else if (in.end_screen_image) {
            const auto index = in.sections.size() + in.music.size();
            g += std::format("[{}:v]scale={}:{}:force_original_aspect_ratio=increase,crop={}:{},setsar=1,{}[esb];",
                             index, settings.width, settings.height, settings.width, settings.height, fade);
            g += video + "[esb]overlay=eof_action=pass[es];";
        } else {
            // Both branches run from the first frame (the copy stays transparent until the end
            // screen; blur and darkening are switched on only there). A trim on one branch of a
            // split made ffmpeg 6.1 cut the soundtrack off without a word.
            const std::string from = "enable='gte(t," + at + ")'";
            g += video + "split=2[esm][ess];[ess]gblur=sigma=" + num(kEndScreenBlur) + ":" + from +
                 ",eq=brightness=-0.18:saturation=0.8:" + from + "," + fade + "[esb];[esm][esb]overlay[es];";
        }
        video = "[es]";
    }
    if (in.subtitles_file) {
        g += video + "subtitles=filename=" + *in.subtitles_file +
             ":force_style='FontSize=" + std::to_string(kSubtitleFontSize) + ",Outline=2,Shadow=0,MarginV=24'[vout]";
    } else {
        g += video + "format=yuv420p[vout]";
    }
    const std::string fmt =
        "aformat=sample_fmts=fltp:sample_rates=" + std::to_string(kAudioRate) + ":channel_layouts=stereo";
    if (in.music.empty()) {
        g += ";" + voice + fmt + "[aout]";
        return g;
    }
    double ducking = 0.0;
    std::string mix_inputs;
    for (std::size_t i = 0; i < in.music.size(); ++i) {
        const auto& m = in.music[i];
        const double fade_in = std::min(kMusicFadeIn, m.length_s / 4.0);
        const double fade_out = std::min(kMusicFadeOut, m.length_s / 4.0);
        const auto delay_ms = std::to_string(std::llround(m.at_s * 1000.0));  // NOLINT(readability-magic-numbers)
        const std::string label = "[m" + std::to_string(i) + "]";
        g += std::format(
            ";[{}:a]atrim=start={}:duration={},asetpts=PTS-STARTPTS,{},volume={}dB,afade=t=in:d={},"
            "afade=t=out:st={}:d={},adelay=delays={}:all=1{}",
            n + i, num(m.offset_s), num(m.length_s), fmt, num(m.volume_db), num(fade_in), num(m.length_s - fade_out),
            num(fade_out), delay_ms, label);
        mix_inputs += label;
        ducking = std::min(ducking, m.ducking_db);
    }
    if (in.music.size() == 1) {
        g += ";" + mix_inputs + "anull[music]";
    } else {
        g += ";" + mix_inputs + "amix=inputs=" + std::to_string(in.music.size()) +
             ":duration=longest:normalize=0[music]";
    }
    g += ";" + voice + fmt +
         ",asplit=2[vmain][vkey];[music][vkey]sidechaincompress=threshold=" + num(kSidechainThreshold) +
         ":ratio=" + num(ducking_ratio(ducking)) +
         ":attack=20:release=500[ducked];[vmain][ducked]amix=inputs=2:duration=first:normalize=0[aout]";
    return g;
}

std::vector<std::string> final_args(const ToolsConfig& tools, const FinalInputs& in, const RenderSettings& settings,
                                    const fs::path& output) {
    std::vector<std::string> args = {tools.ffmpeg, "-hide_banner", "-nostdin", "-y", "-loglevel", "error"};
    for (const auto& s : in.sections) {
        args.insert(args.end(), {"-i", s.string()});
    }
    for (const auto& m : in.music) {
        args.insert(args.end(), {"-stream_loop", "-1", "-i", m.file.string()});
    }
    const bool end_screen = in.end_screen_s > 0.0 && final_length(in) > in.end_screen_s;
    if (end_screen && in.end_screen_video) {
        args.insert(args.end(), {"-stream_loop", "-1", "-i", in.end_screen_video->string()});
    } else if (end_screen && in.end_screen_image) {
        args.insert(args.end(), {"-loop", "1", "-framerate", std::to_string(settings.fps), "-t", num(final_length(in)),
                                 "-i", in.end_screen_image->string()});
    }
    if (in.logo && in.logo->length_s > 0.0) {
        if (in.logo->animated) {
            args.insert(args.end(), {"-i", in.logo->file.string()});
        } else {
            args.insert(args.end(), {"-loop", "1", "-framerate", std::to_string(settings.fps), "-t",
                                     num(final_length(in)), "-i", in.logo->file.string()});
        }
    }
    args.insert(args.end(), {"-filter_complex", final_filter(in, settings), "-map", "[vout]", "-map", "[aout]"});
    add_video_codec(args, settings, false);
    args.insert(args.end(), {"-c:a", "pcm_s16le"});
    add_no_metadata(args);
    args.insert(args.end(), {"-f", "matroska", "-progress", "pipe:1", "-nostats", output.string()});
    return args;
}

std::vector<std::string> loudnorm_measure_args(const ToolsConfig& tools, const fs::path& input) {
    return {tools.ffmpeg,
            "-hide_banner",
            "-nostdin",
            "-i",
            input.string(),
            "-vn",
            "-sn",
            "-dn",
            "-af",
            "loudnorm=I=" + num(kTargetLufs) + ":TP=" + num(kTargetTruePeak) + ":LRA=" + num(kTargetLra) +
                ":print_format=json",
            "-f",
            "null",
            "-progress",
            "pipe:1",
            "-nostats",
            "-"};
}

Result<LoudnormMeasurement> parse_loudnorm(std::string_view ffmpeg_stderr) {
    const std::string_view text = ffmpeg_stderr;
    const auto key = text.rfind("\"input_i\"");
    if (key == std::string_view::npos) {
        return make_error(ErrorCode::Parse, "Hasil pengukuran loudness tidak ditemukan.",
                          std::string(text.substr(text.size() > 500 ? text.size() - 500 : 0)));
    }
    const auto open = text.rfind('{', key);
    const auto close = text.find('}', key);
    if (open == std::string_view::npos || close == std::string_view::npos) {
        return make_error(ErrorCode::Parse, "Hasil pengukuran loudness tidak lengkap.");
    }
    try {
        const auto j = nlohmann::json::parse(text.substr(open, close - open + 1));
        LoudnormMeasurement m;
        m.input_i = json_number(j, "input_i");
        m.input_tp = json_number(j, "input_tp");
        m.input_lra = json_number(j, "input_lra");
        m.input_thresh = json_number(j, "input_thresh");
        m.target_offset = json_number(j, "target_offset");
        if (j.contains("output_i")) {
            m.output_i = json_number(j, "output_i");
            m.output_tp = json_number(j, "output_tp");
            m.output_lra = json_number(j, "output_lra");
        }
        return m;
    } catch (const std::exception& e) {
        return make_error(ErrorCode::Parse, "Hasil pengukuran loudness tidak bisa dibaca.", e.what());
    }
}

std::vector<std::string> loudnorm_apply_args(const ToolsConfig& tools, const fs::path& input,
                                             const LoudnormMeasurement& m, double length_s, const fs::path& output) {
    std::vector<std::string> args = {tools.ffmpeg, "-hide_banner", "-nostdin", "-y",    "-i",   input.string(),
                                     "-map",       "0:v:0",        "-map",     "0:a:0", "-c:v", "copy"};
    if (std::isfinite(m.input_i) && std::isfinite(m.input_tp) && std::isfinite(m.input_thresh)) {
        args.insert(args.end(),
                    {"-af", "loudnorm=I=" + num(kTargetLufs) + ":TP=" + num(kTargetTruePeak) +
                                ":LRA=" + num(kTargetLra) + ":measured_I=" + num(m.input_i) +
                                ":measured_TP=" + num(m.input_tp) + ":measured_LRA=" + num(m.input_lra) +
                                ":measured_thresh=" + num(m.input_thresh) + ":offset=" + num(m.target_offset) +
                                ":linear=true:print_format=json,aresample=" + std::to_string(kAudioRate) +
                                ",apad,atrim=duration=" + num(length_s)});
    }
    args.insert(args.end(), {"-c:a", "aac", "-b:a", "192k", "-ar", std::to_string(kAudioRate)});
    add_no_metadata(args);
    args.insert(args.end(), {"-metadata:s:v:0", "handler_name=", "-metadata:s:a:0", "handler_name=", "-movflags",
                             "+faststart", "-f", "mp4", "-progress", "pipe:1", "-nostats", output.string()});
    return args;
}

}  // namespace tc
