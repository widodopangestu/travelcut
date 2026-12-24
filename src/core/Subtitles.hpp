#pragma once

#include <string>
#include <vector>

#include "core/Models.hpp"

namespace tc {

struct SubtitleCue {
    double start_s{0.0};
    double end_s{0.0};
    std::string text;  // lines separated by '\n'
};

struct SubtitleOptions {
    int max_chars_per_line{42};
    int max_lines{2};
    double max_duration_s{6.0};
    double min_duration_s{0.8};
};

// Splits transcript segments into readable cues: at most max_lines lines of
// max_chars_per_line characters, cut between words (using word timestamps when present).
std::vector<SubtitleCue> make_cues(const std::vector<models::TranscriptSegment>& segments,
                                   const SubtitleOptions& options);

// "HH:MM:SS,mmm"
std::string srt_timestamp(double seconds);

// SubRip text, numbered from 1, with CRLF-free '\n' line endings.
std::string to_srt(const std::vector<SubtitleCue>& cues);

// Reads an .srt file (as written by to_srt or another tool); broken blocks are skipped.
std::vector<SubtitleCue> parse_srt(std::string_view text);

}  // namespace tc
