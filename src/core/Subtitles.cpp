#include "core/Subtitles.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <sstream>

namespace tc {

namespace {

// Number of characters as seen on screen (UTF-8 continuation bytes do not count).
std::size_t display_length(std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

struct TimedWord {
    std::string text;
    double start_s;
    double end_s;
};

// Words of a segment; without word timestamps the segment time is spread by text length.
std::vector<TimedWord> timed_words(const models::TranscriptSegment& segment) {
    std::vector<TimedWord> out;
    if (!segment.words.empty()) {
        for (const auto& w : segment.words) {
            if (!w.text.empty()) {
                out.push_back({w.text, w.start_s, w.end_s});
            }
        }
        return out;
    }
    std::istringstream in(segment.text);
    std::vector<std::string> words;
    std::size_t total = 0;
    for (std::string w; in >> w;) {
        total += display_length(w) + 1;
        words.push_back(std::move(w));
    }
    const double span = std::max(0.0, segment.end_s - segment.start_s);
    double t = segment.start_s;
    for (auto& w : words) {
        const double d =
            total == 0 ? 0.0 : span * static_cast<double>(display_length(w) + 1) / static_cast<double>(total);
        out.push_back({std::move(w), t, t + d});
        t += d;
    }
    return out;
}

}  // namespace

std::vector<SubtitleCue> make_cues(const std::vector<models::TranscriptSegment>& segments,
                                   const SubtitleOptions& options) {
    const auto max_chars = static_cast<std::size_t>(std::max(1, options.max_chars_per_line));
    const auto max_lines = static_cast<std::size_t>(std::max(1, options.max_lines));
    std::vector<SubtitleCue> cues;
    for (const auto& segment : segments) {
        const auto words = timed_words(segment);
        std::vector<std::string> lines;
        std::string line;
        double cue_start = 0.0;
        double cue_end = 0.0;
        bool open = false;
        const auto flush = [&]() {
            if (!line.empty()) {
                lines.push_back(line);
                line.clear();
            }
            if (!lines.empty()) {
                std::string text;
                for (const auto& l : lines) {
                    text += (text.empty() ? "" : "\n") + l;
                }
                cues.push_back({cue_start, cue_end, std::move(text)});
            }
            lines.clear();
            open = false;
        };
        for (const auto& w : words) {
            if (open && (w.end_s - cue_start > options.max_duration_s)) {
                flush();
            }
            if (!line.empty() && display_length(line) + 1 + display_length(w.text) > max_chars) {
                lines.push_back(line);
                line.clear();
                if (lines.size() >= max_lines) {
                    flush();
                }
            }
            if (!open) {
                cue_start = w.start_s;
                open = true;
            }
            line += (line.empty() ? "" : " ") + w.text;
            cue_end = w.end_s;
        }
        flush();
    }
    // Readable timing: a minimum duration, but never overlapping the next cue.
    for (std::size_t i = 0; i < cues.size(); ++i) {
        auto& cue = cues[i];
        cue.end_s = std::max(cue.end_s, cue.start_s + options.min_duration_s);
        if (i + 1 < cues.size()) {
            cue.end_s = std::min(cue.end_s, cues[i + 1].start_s);
        }
        cue.end_s = std::max(cue.end_s, cue.start_s);
    }
    return cues;
}

std::string srt_timestamp(double seconds) {
    const auto total_ms = static_cast<long long>(std::llround(std::max(0.0, seconds) * 1000.0));  // NOLINT
    const long long ms = total_ms % 1000;                                                         // NOLINT
    const long long s = (total_ms / 1000) % 60;                                                   // NOLINT
    const long long m = (total_ms / 60000) % 60;                                                  // NOLINT
    const long long h = total_ms / 3600000;                                                       // NOLINT
    return std::format("{:02}:{:02}:{:02},{:03}", h, m, s, ms);
}

std::string to_srt(const std::vector<SubtitleCue>& cues) {
    std::string out;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        out += std::to_string(i + 1) + "\n" + srt_timestamp(cues[i].start_s) + " --> " + srt_timestamp(cues[i].end_s) +
               "\n" + cues[i].text + "\n\n";
    }
    return out;
}

namespace {

std::optional<double> parse_srt_time(std::string_view t) {
    // HH:MM:SS,mmm
    constexpr std::size_t kLength = 12;
    if (t.size() < kLength || t[2] != ':' || t[5] != ':' || (t[8] != ',' && t[8] != '.')) {
        return std::nullopt;
    }
    int h = 0;
    int m = 0;
    int s = 0;
    int ms = 0;
    const auto field = [&t](std::size_t at, std::size_t len, int& out) {
        const auto [end, ec] = std::from_chars(t.data() + at, t.data() + at + len, out);
        return ec == std::errc{} && end == t.data() + at + len;
    };
    if (!field(0, 2, h) || !field(3, 2, m) || !field(6, 2, s) || !field(9, 3, ms)) {  // NOLINT
        return std::nullopt;
    }
    return h * 3600.0 + m * 60.0 + s + ms / 1000.0;  // NOLINT(readability-magic-numbers)
}

}  // namespace

std::vector<SubtitleCue> parse_srt(std::string_view text) {
    std::vector<SubtitleCue> cues;
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at <= text.size()) {
        auto next = text.find('\n', at);
        if (next == std::string_view::npos) {
            next = text.size();
        }
        std::string line(text.substr(at, next - at));
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        at = next + 1;
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto arrow = lines[i].find(" --> ");
        if (arrow == std::string::npos) {
            continue;
        }
        const auto from = parse_srt_time(std::string_view(lines[i]).substr(0, arrow));
        const auto to = parse_srt_time(std::string_view(lines[i]).substr(arrow + 5));  // NOLINT
        if (!from || !to) {
            continue;
        }
        SubtitleCue cue{*from, *to, ""};
        for (++i; i < lines.size() && !lines[i].empty(); ++i) {
            cue.text += (cue.text.empty() ? "" : "\n") + lines[i];
        }
        cues.push_back(std::move(cue));
    }
    return cues;
}

}  // namespace tc
