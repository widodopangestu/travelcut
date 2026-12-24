#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "core/AudioAnalysis.hpp"
#include "core/Config.hpp"
#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// Rules of the Bank Musik (Fase 11) that need no ffmpeg and no AI.

inline constexpr int kOverusedInRecent = 3;  // a song in this many of the last 5 projects is "sering dipakai"

// "YouTube Audio Library", "NCS", ...; "lainnya" shows the site name the user wrote.
std::string source_label(const models::MusicTrack& track);
std::string source_label(models::MusicSource source);
// Free text of a version-1 library ("YouTube Audio Library", "Pixabay Music", ...).
std::pair<models::MusicSource, std::string> source_from_text(std::string_view text);

// Upgrades music_library.json version 1 (free-text source) to version 2.
Result<void> migrate_music_library_v1(nlohmann::json& document);

struct LicenseCheck {
    std::vector<std::string> missing;   // Indonesian field names
    std::vector<std::string> warnings;  // NC/ND and similar
    [[nodiscard]] bool complete() const { return missing.empty(); }
};

// Source, license type, page URL, proof file (that exists) and credit line are all required.
LicenseCheck check_license(const Paths& paths, const models::MusicTrack& track);
// The same when it is already known whether the proof file exists.
LicenseCheck check_license_fields(const models::MusicTrack& track, bool proof_exists);
// Only the NC/ND warnings of a license text.
std::vector<std::string> license_warnings(std::string_view license);

std::filesystem::path music_file_path(const Paths& paths, const std::string& relative);

// Usable by the music and render stages: license complete and the song file exists.
bool track_usable(const Paths& paths, const models::MusicTrack& track);

// The library, or an empty one when the file does not exist yet.
Result<models::MusicLibrary> load_music_library(const Paths& paths);
// Changes the library under music/music_library.lock and saves it.
Result<models::MusicLibrary> change_music_library(const Paths& paths,
                                                  const std::function<Result<void>(models::MusicLibrary&)>& change,
                                                  const std::stop_token& stop = {});

// "Ombak Pagi.mp3" -> "ombak-pagi"; unique within the library.
std::string make_track_id(const models::MusicLibrary& library, std::string_view title);

// Moods and story parts from the measurements alone, when no AI answers.
struct MusicTags {
    std::vector<std::string> moods;
    std::vector<std::string> story_parts;
    std::string reason;
};
MusicTags rule_tags(const AudioFeatures& features, const MusicConfig& config);
AudioFeatures features_of(const models::MusicTrack& track);

// Story part of a format section ("hook" -> "pembuka"); empty when none lists it.
std::string story_part_of(const MusicConfig& config, std::string_view section_id);

// ---- stock and usage

struct TrackUsage {
    std::string id;
    int uses{0};
    int projects{0};
    std::optional<std::string> last_used;
    bool overused{false};  // in kOverusedInRecent of the last kRecentProjects projects
};

struct MoodStock {
    std::string mood;
    std::string label;
    int usable{0};      // license complete
    int incomplete{0};  // tagged with the mood, license not yet complete
    int target{0};
    int short_by{0};
};

struct MusicStock {
    std::vector<MoodStock> moods;   // config order
    std::vector<TrackUsage> usage;  // library order
    int usable{0};
    int incomplete{0};
    std::vector<std::string> untagged;  // track ids without a mood from the list
};

MusicStock music_stock(const Paths& paths, const models::MusicLibrary& library, const models::MusicHistory& history,
                       const MusicConfig& config);

// Search suggestions from the mood list (no AI): one per mood that is short.
models::SongSearchList rule_search(const MusicStock& stock, const MusicConfig& config, const std::string& now);

}  // namespace tc
