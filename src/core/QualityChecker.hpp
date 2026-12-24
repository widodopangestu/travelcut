#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/Format.hpp"
#include "core/Models.hpp"
#include "core/QualityStandard.hpp"
#include "services/QualityProbe.hpp"

namespace tc {

// The rendered file as ffprobe sees it.
struct RenderedFile {
    int width{0};
    int height{0};
    double fps{0.0};
    bool has_audio{false};
    bool has_location{false};  // GPS coordinates in the file's metadata
};

// One thumbnail as measured from its image file.
struct ThumbnailFacts {
    std::string file;
    std::string text;
    bool exists{false};
    int width{0};
    int height{0};
    std::uint64_t bytes{0};
    std::optional<double> contrast;     // text against its surroundings, as a WCAG contrast ratio
    std::optional<double> text_height;  // px per line at the small size
};

// Everything the checker reads. Optional pointers are documents that may not exist yet.
struct QualityInputs {
    const models::RenderInfo* render{nullptr};  // required
    const VideoFormat* format{nullptr};         // required
    RenderedFile file;
    MediaMeasurements media;
    int expected_width{0};
    int expected_height{0};
    double expected_fps{0.0};
    const models::EditPlan* plan{nullptr};
    const models::ClipList* clips{nullptr};
    const models::Transcript* transcript{nullptr};
    std::optional<std::string> srt;  // contents of the .srt next to the video
    const models::YoutubeMetadata* youtube{nullptr};
    const models::ThumbnailSet* thumbnails{nullptr};
    std::vector<ThumbnailFacts> thumbnail_facts;
    const models::MusicPlan* music{nullptr};
    const models::MusicLibrary* library{nullptr};
    // Proof files checked on disk, by track id; a track missing here counts its proof as
    // present when proof_file is filled in.
    std::map<std::string, bool> proof_exists;
    std::vector<std::string> places;  // glossary place names
    bool brand_logo{false};           // brand/logo.png or intro.* exists
    std::optional<SafeZone> safe_zone;
    QualityStandard standard;
};

// Rule ids, grouped by aspect of the DESIGN table ("audio.loudness", "teks.area_aman", ...).
// Every rule gives at least one finding: green when it passes, "belum_berlaku" when the
// feature it needs is not built yet.
std::vector<models::Finding> check_quality(const QualityInputs& in);

// Counts per level.
struct FindingCounts {
    int green{0};
    int yellow{0};
    int red{0};
    int not_applicable{0};
};
FindingCounts count_findings(const std::vector<models::Finding>& findings);

// The report as text for the terminal, grouped by aspect, red first within each group.
std::string quality_report_text(const models::QualityReport& report, bool color);

// Levenshtein distance on lower-cased UTF-8 bytes (enough for Indonesian place names).
int edit_distance(std::string_view a, std::string_view b);

}  // namespace tc
