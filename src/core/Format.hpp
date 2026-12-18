#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Embedded.hpp"
#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Paths.hpp"

namespace tc {

struct FormatSection {
    std::string id;
    std::string title;
    double share{0.0};  // part of the total duration (all shares add up to 1)
    bool optional{false};
    std::string description;
};
TC_DEFINE_JSON(FormatSection, id, title, share, optional, description)

// A video format from data/formats/<id>.yaml (story sections, target duration, rules).
struct VideoFormat {
    int schema_version{1};
    std::string id;
    std::string name;
    std::string aspect{"16:9"};
    double target_duration_s{0.0};
    double min_duration_s{60.0};
    double end_screen_s{20.0};
    double min_segment_s{1.5};
    double max_footage_use{0.6};
    std::vector<FormatSection> sections;
    std::vector<std::string> music_moods;

    [[nodiscard]] const FormatSection* section(std::string_view section_id) const;
};
TC_DEFINE_JSON(VideoFormat, schema_version, id, name, aspect, target_duration_s, min_duration_s, end_screen_s,
               min_segment_s, max_footage_use, sections, music_moods)

// The user's data/formats/<id>.yaml if present, otherwise the built-in default.
Result<VideoFormat> load_format(const Paths& paths, std::string_view id,
                                std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// Target length of the video: the format's target, but at most max_footage_use of the usable
// footage (a short trip cannot fill 12 minutes), and never below min_duration_s.
double effective_target_s(const VideoFormat& format, double usable_footage_s);

}  // namespace tc
