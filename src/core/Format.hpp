#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Embedded.hpp"
#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Models.hpp"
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

enum class FormatPlanner { Story, Shorts };
NLOHMANN_JSON_SERIALIZE_ENUM(FormatPlanner, {{FormatPlanner::Story, "cerita"}, {FormatPlanner::Shorts, "shorts"}})

// How a clip wider than the video (landscape clip in a 9:16 video) is fitted.
enum class WideClips { BlurBackground, Center, FollowPeople };
NLOHMANN_JSON_SERIALIZE_ENUM(WideClips, {{WideClips::BlurBackground, "latar_blur"},
                                         {WideClips::Center, "tengah"},
                                         {WideClips::FollowPeople, "ikuti_orang"}})

// Section in which each on-screen card is shown.
struct FormatCards {
    std::optional<std::string> biaya;
    std::optional<std::string> nilai_anak;
};
TC_DEFINE_JSON(FormatCards, biaya, nilai_anak)

// A shot the shot list gets for projects that make this format.
struct FormatExtraShot {
    std::string id;
    models::ShotCategory category{models::ShotCategory::Reaction};
    std::optional<models::Orientation> orientation;
    std::string description;
    std::string tips;
};
TC_DEFINE_JSON(FormatExtraShot, id, category, orientation, description, tips)

// A video format from data/formats/<id>.yaml (story sections, target duration, rules).
struct VideoFormat {
    int schema_version{1};
    std::string id;
    std::string name;
    std::string aspect{"16:9"};
    int outputs{1};
    FormatPlanner planner{FormatPlanner::Story};
    WideClips wide_clips{WideClips::BlurBackground};
    double target_duration_s{0.0};
    double min_duration_s{60.0};
    std::optional<double> max_duration_s;
    double end_screen_s{20.0};
    double min_segment_s{1.5};
    double max_footage_use{0.6};
    std::vector<FormatSection> sections;
    std::vector<std::string> music_moods;
    FormatCards cards;
    std::vector<std::string> editing_rules;
    std::vector<std::string> title_patterns;
    std::vector<FormatExtraShot> extra_shots;

    [[nodiscard]] const FormatSection* section(std::string_view section_id) const;
    [[nodiscard]] bool portrait() const { return aspect == "9:16"; }
};
TC_DEFINE_JSON(VideoFormat, schema_version, id, name, aspect, outputs, planner, wide_clips, target_duration_s,
               min_duration_s, max_duration_s, end_screen_s, min_segment_s, max_footage_use, sections, music_moods,
               cards, editing_rules, title_patterns, extra_shots)

// One problem in a format file, in Indonesian; `field` names what to fix (e.g. "sections.2.share").
struct FormatIssue {
    std::string field;
    std::string message;
};

// Structure check beyond the JSON schema: shares add up to 1, unique section ids, durations in
// order, card sections exist, ... Empty when the format can be used.
std::vector<FormatIssue> validate_format(const VideoFormat& format);

// Ids of every format: built-in defaults and the user's own files, sorted.
std::vector<std::string> format_ids(const Paths& paths,
                                    std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// Parses and checks a format document (schema + validate_format). `label` names it in messages.
Result<VideoFormat> parse_format(const nlohmann::json& json, const std::string& label);

// Writes the user's data/formats/<id>.yaml after the same checks as parse_format. The id in the
// document must match `id`.
Result<void> save_format(const Paths& paths, const std::string& id, const nlohmann::json& document);

// The built-in format document, for "kembalikan ke bawaan"; NotFound for the user's own formats.
Result<nlohmann::json> default_format_document(std::string_view id,
                                               std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// ---------------------------------------------------------------- outputs

// One video the project makes: the main format, or one of the extra formats. Formats with more
// than one output (Shorts) give ids "<format>-1", "<format>-2", ...
struct VideoOutput {
    std::string id;      // file names: edit_plan.<id>.json, render.<id>.json, ...
    std::string format;  // format id
    int index{0};        // 1-based among the format's outputs; 0 for a single output
    bool main{false};
};

// The outputs of a project, main first. Formats that cannot be loaded are an error.
Result<std::vector<VideoOutput>> project_outputs(const Paths& paths, const models::Project& project);

// The format id of an output id ("shorts-2" -> "shorts"; "panduan_keluarga" stays).
std::string format_of_output(std::string_view output_id);

// The user's data/formats/<id>.yaml if present, otherwise the built-in default.
Result<VideoFormat> load_format(const Paths& paths, std::string_view id,
                                std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// Target length of the video: the format's target, but at most max_footage_use of the usable
// footage (a short trip cannot fill 12 minutes), and never below min_duration_s.
double effective_target_s(const VideoFormat& format, double usable_footage_s);

}  // namespace tc
