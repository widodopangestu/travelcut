#include "services/FFmpeg.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>

#include <nlohmann/json.hpp>

#include "core/TimeUtil.hpp"

namespace tc {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr double kMicro = 1e-6;
constexpr int kProxyShortSide = 540;
constexpr int kFullTurn = 360;
constexpr int kStderrTailBytes = 2000;

std::optional<double> to_double(std::string_view text) {
    double value = 0.0;
    const auto* end = text.data() + text.size();  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr == text.data()) {
        return std::nullopt;
    }
    return value;
}

std::optional<double> json_number(const json& j, const char* key) {
    if (!j.contains(key)) {
        return std::nullopt;
    }
    const auto& v = j.at(key);
    if (v.is_number()) {
        return v.get<double>();
    }
    if (v.is_string()) {
        return to_double(v.get<std::string>());
    }
    return std::nullopt;
}

std::optional<std::string> tag(const json& owner, std::string_view key) {
    if (!owner.contains("tags") || !owner.at("tags").is_object()) {
        return std::nullopt;
    }
    for (const auto& [k, v] : owner.at("tags").items()) {
        if (v.is_string() && std::ranges::equal(k, key, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            })) {
            auto s = v.get<std::string>();
            if (!s.empty()) {
                return s;
            }
        }
    }
    return std::nullopt;
}

// "30000/1001" -> 29.97; "0/0" -> nullopt.
std::optional<double> parse_rate(const json& stream, const char* key) {
    if (!stream.contains(key) || !stream.at(key).is_string()) {
        return std::nullopt;
    }
    const auto text = stream.at(key).get<std::string>();
    const auto slash = text.find('/');
    if (slash == std::string::npos) {
        return to_double(text);
    }
    const auto num = to_double(std::string_view(text).substr(0, slash));
    const auto den = to_double(std::string_view(text).substr(slash + 1));
    if (!num || !den || *den == 0.0 || *num == 0.0) {
        return std::nullopt;
    }
    return *num / *den;
}

int normalize_rotation(double degrees) {
    const int quarter = static_cast<int>(std::lround(degrees / 90.0)) * 90;  // NOLINT(readability-magic-numbers)
    return ((quarter % kFullTurn) + kFullTurn) % kFullTurn;
}

// Display matrix rotation is counter-clockwise (-90 = turn 90 degrees clockwise to display);
// the legacy "rotate" tag is already clockwise.
int stream_rotation(const json& stream) {
    if (stream.contains("side_data_list") && stream.at("side_data_list").is_array()) {
        for (const auto& side : stream.at("side_data_list")) {
            if (auto r = json_number(side, "rotation")) {
                return normalize_rotation(-*r);
            }
        }
    }
    if (auto r = tag(stream, "rotate")) {
        if (auto v = to_double(*r)) {
            return normalize_rotation(*v);
        }
    }
    return 0;
}

std::optional<std::string> first_tag(const json& format, const json& video,
                                     std::initializer_list<std::string_view> keys) {
    for (const auto key : keys) {
        if (auto v = tag(format, key)) {
            return v;
        }
        if (auto v = tag(video, key)) {
            return v;
        }
    }
    return std::nullopt;
}

std::string stderr_tail(const std::string& err) {
    if (err.size() <= static_cast<std::size_t>(kStderrTailBytes)) {
        return err;
    }
    return "..." + err.substr(err.size() - kStderrTailBytes);
}

}  // namespace

std::optional<std::pair<double, double>> parse_iso6709(std::string_view text) {
    // Sign-prefixed decimal degrees: +lat+lon[+alt][/]
    std::vector<double> values;
    std::size_t pos = 0;
    while (pos < text.size() && values.size() < 3) {
        if (text[pos] != '+' && text[pos] != '-') {
            break;
        }
        std::size_t end = pos + 1;
        while (end < text.size() && (std::isdigit(static_cast<unsigned char>(text[end])) != 0 || text[end] == '.')) {
            ++end;
        }
        auto v = to_double(text.substr(text[pos] == '+' ? pos + 1 : pos, end - (text[pos] == '+' ? pos + 1 : pos)));
        if (!v) {
            return std::nullopt;
        }
        values.push_back(*v);
        pos = end;
    }
    if (values.size() < 2 || std::abs(values[0]) > 90.0 || std::abs(values[1]) > 180.0) {  // NOLINT
        return std::nullopt;
    }
    return std::pair{values[0], values[1]};
}

Result<MediaInfo> parse_ffprobe_json(std::string_view json_text, std::string_view label) {
    const auto doc = json::parse(json_text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        return make_error(ErrorCode::Parse,
                          "Metadata " + std::string(label) + " tidak bisa dibaca (output ffprobe bukan JSON).",
                          std::string(json_text.substr(0, 200)));  // NOLINT(readability-magic-numbers)
    }
    const json empty = json::object();
    const json& format = doc.contains("format") ? doc.at("format") : empty;
    MediaInfo info;
    const json* video = &empty;
    if (doc.contains("streams") && doc.at("streams").is_array()) {
        for (const auto& stream : doc.at("streams")) {
            const auto type = stream.value("codec_type", "");
            const bool attached_pic =
                stream.contains("disposition") && stream.at("disposition").value("attached_pic", 0) == 1;
            if (type == "video" && !info.has_video && !attached_pic) {
                info.has_video = true;
                video = &stream;
            } else if (type == "audio") {
                info.has_audio = true;
            }
        }
    }
    if (!info.has_video) {
        return make_error(ErrorCode::Unsupported, std::string(label) + " tidak berisi gambar video, jadi dilewati.");
    }
    info.coded_width = video->value("width", 0);
    info.coded_height = video->value("height", 0);
    info.video_codec = video->value("codec_name", "");
    info.rotation = stream_rotation(*video);
    info.fps = parse_rate(*video, "avg_frame_rate").value_or(parse_rate(*video, "r_frame_rate").value_or(0.0));
    info.duration_s = json_number(format, "duration").value_or(json_number(*video, "duration").value_or(0.0));
    if (info.duration_s <= 0.0) {
        return make_error(ErrorCode::Parse, "Durasi " + std::string(label) + " tidak diketahui; file mungkin rusak.");
    }

    // Apple's creationdate keeps the local time zone; creation_time is UTC.
    for (const auto* key : {"com.apple.quicktime.creationdate", "creation_time", "date"}) {
        if (auto raw = first_tag(format, *video, {key})) {
            if (auto ts = normalize_timestamp(*raw)) {
                info.recorded_at = ts;
                break;
            }
        }
    }
    info.make = first_tag(format, *video, {"com.apple.quicktime.make", "com.android.manufacturer", "make"});
    info.model = first_tag(format, *video, {"com.apple.quicktime.model", "com.android.model", "model"});
    if (auto loc = first_tag(format, *video, {"com.apple.quicktime.location.ISO6709", "location"})) {
        if (auto ll = parse_iso6709(*loc)) {
            info.latitude = ll->first;
            info.longitude = ll->second;
        }
    }
    return info;
}

std::vector<std::string> ffprobe_args(const ToolsConfig& tools, const fs::path& input) {
    return {tools.ffprobe, "-v", "error", "-print_format", "json", "-show_format", "-show_streams", input.string()};
}

std::vector<std::string> proxy_args(const ToolsConfig& tools, const fs::path& input, const fs::path& output,
                                    bool has_audio) {
    const auto side = std::to_string(kProxyShortSide);
    std::vector<std::string> args = {
        tools.ffmpeg, "-hide_banner",
        "-nostdin",   "-y",
        "-loglevel",  "error",
        "-i",         input.string(),
        "-map",       "0:v:0",
        "-vf",        "scale='if(gt(iw,ih),-2," + side + ")':'if(gt(iw,ih)," + side + ",-2)',format=yuv420p",
        "-c:v",       "libx264",
        "-preset",    "veryfast",
        "-crf",       "26",
        "-g",         "60"};
    if (has_audio) {
        args.insert(args.end(), {"-map", "0:a:0", "-c:a", "aac", "-b:a", "128k", "-ac", "2"});
    } else {
        args.emplace_back("-an");
    }
    args.insert(args.end(), {"-map_metadata", "-1", "-sn", "-dn", "-movflags", "+faststart", "-f", "mp4", "-progress",
                             "pipe:1", "-nostats", output.string()});
    return args;
}

std::vector<std::string> speech_audio_args(const ToolsConfig& tools, const fs::path& input, const fs::path& output) {
    return {tools.ffmpeg, "-hide_banner", "-nostdin", "-y",       "-loglevel",    "error",
            "-i",         input.string(), "-map",     "0:a:0",    "-vn",          "-ac",
            "1",          "-ar",          "16000",    "-c:a",     "pcm_f32le",    "-f",
            "f32le",      "-progress",    "pipe:1",   "-nostats", output.string()};
}

std::vector<std::string> analysis_frames_args(const ToolsConfig& tools, const fs::path& input, int width, int height,
                                              double fps) {
    const std::string filter =
        std::format("fps={},scale={}:{}:flags=area:out_range=full,format=gray", fps, width, height);
    return {tools.ffmpeg, "-hide_banner", "-nostdin", "-loglevel", "error",    "-i",       input.string(), "-map",
            "0:v:0",      "-vf",          filter,     "-f",        "rawvideo", "-pix_fmt", "gray",         "pipe:1"};
}

std::vector<std::string> analysis_audio_args(const ToolsConfig& tools, const fs::path& input) {
    return {tools.ffmpeg, "-hide_banner", "-nostdin", "-loglevel", "error", "-i",  input.string(),
            "-map",       "0:a:0",        "-vn",      "-ac",       "1",     "-ar", "16000",
            "-c:a",       "pcm_f32le",    "-f",       "f32le",     "pipe:1"};
}

std::vector<std::string> keyframe_args(const ToolsConfig& tools, const fs::path& input, double time_s,
                                       const fs::path& output) {
    return {tools.ffmpeg,   "-hide_banner",
            "-nostdin",     "-y",
            "-loglevel",    "error",
            "-ss",          std::format("{:.3f}", time_s),
            "-i",           input.string(),
            "-map",         "0:v:0",
            "-frames:v",    "1",
            output.string()};
}

std::optional<double> FFmpegProgressParser::feed(std::string_view line) {
    double percent = -1.0;
    if (line == "progress=end") {
        percent = 100.0;  // NOLINT(readability-magic-numbers)
    } else {
        // out_time_us is preferred; out_time_ms is (despite its name) also microseconds.
        for (const std::string_view key : {"out_time_us=", "out_time_ms="}) {
            if (line.starts_with(key)) {
                if (auto us = to_double(line.substr(key.size())); us && duration_s_ > 0.0) {
                    percent = std::clamp(*us * kMicro / duration_s_ * 100.0, 0.0, 99.9);  // NOLINT
                }
            }
        }
    }
    if (percent < 0.0 || percent <= last_percent_) {
        return std::nullopt;
    }
    last_percent_ = percent;
    return percent;
}

Result<MediaInfo> FFmpegRunner::probe(const fs::path& input, std::stop_token stop) {
    ProcessOptions options;
    options.timeout = std::chrono::seconds(60);  // NOLINT(readability-magic-numbers)
    options.stop = std::move(stop);
    auto result = process_.run(ffprobe_args(tools_, input), options);
    if (!result) {
        if (result.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound,
                              "ffprobe tidak ditemukan. Pasang FFmpeg lalu jalankan travelcut doctor.",
                              result.error().detail);
        }
        return tl::unexpected(result.error());
    }
    if (result->exit_code != 0) {
        return make_error(ErrorCode::Process,
                          "File " + input.filename().string() + " tidak bisa dibaca ffprobe; file mungkin rusak.",
                          stderr_tail(result->err));
    }
    return parse_ffprobe_json(result->out, input.filename().string());
}

Result<void> FFmpegRunner::run(const std::vector<std::string>& args, double duration_s,
                               const PercentCallback& on_percent, std::stop_token stop, std::string_view label) {
    auto result = run_capture(args, duration_s, on_percent, std::move(stop), label);
    if (!result) {
        return tl::unexpected(result.error());
    }
    return {};
}

Result<std::string> FFmpegRunner::run_capture(const std::vector<std::string>& args, double duration_s,
                                              const PercentCallback& on_percent, std::stop_token stop,
                                              std::string_view label,
                                              const std::optional<std::filesystem::path>& working_dir) {
    FFmpegProgressParser parser(duration_s);
    ProcessOptions options;
    options.stop = std::move(stop);
    options.working_dir = working_dir;
    options.on_stdout_line = [&](std::string_view line) {
        if (auto percent = parser.feed(line); percent && on_percent) {
            on_percent(*percent);
        }
    };
    auto result = execute(args, std::move(options), duration_s, label);
    if (!result) {
        return tl::unexpected(result.error());
    }
    return std::move(result->err);
}

Result<void> FFmpegRunner::stream(const std::vector<std::string>& args, double duration_s,
                                  const std::function<void(std::string_view)>& on_data, std::stop_token stop,
                                  std::string_view label) {
    ProcessOptions options;
    options.stop = std::move(stop);
    options.on_stdout_data = on_data;
    auto result = execute(args, std::move(options), duration_s, label);
    if (!result) {
        return tl::unexpected(result.error());
    }
    return {};
}

Result<ProcessResult> FFmpegRunner::execute(const std::vector<std::string>& args, ProcessOptions options,
                                            double duration_s, std::string_view label) {
    // Generous: a 4K clip on a slow CPU can take several times its own length.
    options.timeout = std::chrono::seconds(600) +                                          // NOLINT
                      std::chrono::seconds(static_cast<std::int64_t>(duration_s * 20.0));  // NOLINT
    auto result = process_.run(args, options);
    if (!result) {
        if (result.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound,
                              "ffmpeg tidak ditemukan. Pasang FFmpeg lalu jalankan travelcut doctor.",
                              result.error().detail);
        }
        return tl::unexpected(result.error());
    }
    if (result->exit_code != 0) {
        return make_error(ErrorCode::Process,
                          "ffmpeg gagal saat " + std::string(label) +
                              ". Jalankan ulang dengan --verbose dan lihat log untuk detailnya.",
                          stderr_tail(result->err));
    }
    return std::move(*result);
}

}  // namespace tc
