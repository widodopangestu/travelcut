#pragma once

#include <set>
#include <string>
#include <vector>

#include "core/Models.hpp"

namespace tc {

constexpr int kRecentProjects = 5;           // songs used by this many recent other projects are avoided
constexpr double kDefaultMusicDb = -18.0;    // music under speech-free footage
constexpr double kDefaultDuckingDb = -10.0;  // extra reduction while someone speaks

struct MusicRequest {
    std::string project;
    std::string format;
    std::vector<std::pair<std::string, std::string>> sections;  // section id, music mood (in order)
    std::vector<double> durations;                              // section durations in seconds
    std::vector<std::string> story_parts;  // story part per section (optional): a song tagged for it wins ties
};

struct MusicChoice {
    models::MusicPlan plan;
    std::vector<std::string> warnings;  // Indonesian
};

// Picks one song per story section: same mood first, then a song long enough for the section
// (shorter ones loop), avoiding songs that recent other projects used and songs already used
// earlier in this video. Consecutive sections with the same mood keep playing the same song
// (its start offset continues). `available` holds the track ids whose file exists.
MusicChoice pick_music(const MusicRequest& request, const models::MusicLibrary& library,
                       const models::MusicHistory& history, const std::set<std::string>& available);

// Track ids used by the `count` most recent projects other than `project`.
std::set<std::string> recently_used(const models::MusicHistory& history, const std::string& project,
                                    int count = kRecentProjects);

// Replaces this project's entries for `format` with the songs in `plan`.
void record_use(models::MusicHistory& history, const models::MusicPlan& plan, const std::string& project,
                const std::string& used_at);

}  // namespace tc
