#include "services/QualityProbe.hpp"

#include <charconv>
#include <format>

namespace tc {

namespace {

std::string num(double v) {
    return std::format("{:g}", v);
}

// The number right after `key` in `line` (spaces skipped).
std::optional<double> number_after(std::string_view line, std::string_view key) {
    const auto pos = line.find(key);
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    auto rest = line.substr(pos + key.size());
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    if (rest.starts_with("-inf")) {
        return -std::numeric_limits<double>::infinity();
    }
    double value = 0.0;
    const auto [end, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), value);
    if (ec != std::errc{}) {
        return std::nullopt;
    }
    return value;
}

// Tracks start/end pairs of one detector.
struct SpanCollector {
    std::vector<TimeSpan> spans;
    std::optional<double> open;

    void start(double t) { open = t; }
    void end(double t) {
        spans.push_back({open.value_or(0.0), t});
        open.reset();
    }
    std::vector<TimeSpan> finish(double duration_s) {
        if (open && duration_s > *open) {
            spans.push_back({*open, duration_s});
        }
        return std::move(spans);
    }
};

}  // namespace

std::vector<std::string> quality_probe_args(const ToolsConfig& tools, const std::filesystem::path& input,
                                            const QualityStandard& standard, bool has_audio) {
    const auto& img = standard.image;
    const auto& aud = standard.audio;
    std::string graph = std::format("[0:v]blackdetect=d={}:pix_th={},freezedetect=n={}dB:d={}[v]", num(img.black_min_s),
                                    num(img.black_pixel_threshold), num(img.freeze_noise_db), num(img.freeze_max_s));
    if (has_audio) {
        graph += std::format(";[0:a]ebur128=peak=true:framelog=verbose,silencedetect=n={}dB:d={}[a]",
                             num(aud.silence_db), num(aud.silence_max_s));
    }
    std::vector<std::string> args = {
        tools.ffmpeg, "-hide_banner", "-nostdin",     "-nostats",        "-loglevel", "info", "-progress",
        "pipe:1",     "-i",           input.string(), "-filter_complex", graph,       "-map", "[v]"};
    if (has_audio) {
        args.insert(args.end(), {"-map", "[a]"});
    }
    args.insert(args.end(), {"-f", "null", "-"});
    return args;
}

MediaMeasurements parse_quality_log(std::string_view log, double duration_s) {
    MediaMeasurements m;
    SpanCollector black;
    SpanCollector frozen;
    SpanCollector silent;
    bool in_summary = false;
    std::size_t at = 0;
    while (at < log.size()) {
        auto next = log.find('\n', at);
        if (next == std::string_view::npos) {
            next = log.size();
        }
        const auto line = log.substr(at, next - at);
        at = next + 1;
        if (line.find("black_start:") != std::string_view::npos) {
            const auto s = number_after(line, "black_start:");
            const auto e = number_after(line, "black_end:");
            if (s && e) {
                black.spans.push_back({*s, *e});
            }
        } else if (line.find("freeze_start:") != std::string_view::npos) {
            frozen.start(number_after(line, "freeze_start:").value_or(0.0));
        } else if (line.find("freeze_end:") != std::string_view::npos) {
            frozen.end(number_after(line, "freeze_end:").value_or(duration_s));
        } else if (line.find("silence_start:") != std::string_view::npos) {
            silent.start(number_after(line, "silence_start:").value_or(0.0));
        } else if (line.find("silence_end:") != std::string_view::npos) {
            silent.end(number_after(line, "silence_end:").value_or(duration_s));
        } else if (line.find("Summary:") != std::string_view::npos) {
            in_summary = true;
        } else if (in_summary) {
            if (auto v = number_after(line, "I:"); v && line.find("LUFS") != std::string_view::npos) {
                m.integrated_lufs = v;
            } else if (auto r = number_after(line, "LRA:"); r && line.find("LU") != std::string_view::npos) {
                m.loudness_range = r;
            } else if (auto p = number_after(line, "Peak:"); p && line.find("dBFS") != std::string_view::npos) {
                m.true_peak_db = p;
            }
        }
    }
    m.black = black.finish(duration_s);
    m.frozen = frozen.finish(duration_s);
    m.silent = silent.finish(duration_s);
    return m;
}

}  // namespace tc
