#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/AudioAnalysis.hpp"
#include "core/Config.hpp"
#include "core/MusicCatalog.hpp"
#include "core/Paths.hpp"
#include "services/ProcessRunner.hpp"
#include "services/llm/LlmCall.hpp"
#include "stages/IStage.hpp"

namespace tc {

// Bank Musik (Fase 11): songs come in only through music/inbox/ (or an upload into it), never
// from a download by the program.

inline constexpr std::chrono::seconds kInboxSettle{5};  // newer files may still be copying
inline constexpr double kMaxSongMinutes = 20.0;
inline constexpr std::string_view kMusicTaggingTask = "music_tagging";
inline constexpr std::string_view kMusicSearchTask = "music_search";

bool is_song_file(const std::filesystem::path& file);
bool is_proof_file(const std::filesystem::path& file);

struct InboxFile {
    std::string name;
    std::uintmax_t size{0};
    bool settling{false};  // still being copied (changed in the last few seconds)
    bool song{false};      // false: a proof file waiting for its song, or a file that is ignored
};
std::vector<InboxFile> list_inbox(const Paths& paths, std::chrono::seconds settle = kInboxSettle);
// Songs in the inbox that are ready to import.
int inbox_ready(const Paths& paths, std::chrono::seconds settle = kInboxSettle);

struct SongFacts {
    double duration_s{0.0};
    std::string title;
    std::string artist;
    AudioFeatures features;
    std::optional<double> loudness_lufs;
    std::optional<double> true_peak_db;
};
// ffprobe (length, title and artist tags), a decoding pass for AudioAnalyzer and a loudnorm
// measurement for the loudness.
Result<SongFacts> analyze_song(IProcessRunner& process, const ToolsConfig& tools, const std::filesystem::path& file,
                               const std::stop_token& stop);

struct MusicBankDeps {
    IProcessRunner& process;
    LlmProviderFactory llm;  // empty: no AI (moods from the measurements)
};

struct ImportFailure {
    std::string file;
    std::string reason;
};

struct ImportReport {
    std::vector<std::string> added;       // track ids
    std::vector<std::string> duplicates;  // file names (moved to inbox/duplikat/)
    std::vector<ImportFailure> failed;    // moved to inbox/gagal/
    std::vector<std::string> waiting;     // still being copied
    std::vector<std::string> ai_problems;
    [[nodiscard]] std::string summary() const;  // Indonesian, one line
};

// Imports every settled song in music/inbox/ (and songs put straight into music/library/ that
// the library does not know yet): analyse, move into music/library/ as <id>.<ext> together with
// a proof file of the same name, tag the moods, record. Each song is saved on its own, so a
// stop keeps the songs already done.
Result<ImportReport> import_music(const Paths& paths, const Config& config, MusicBankDeps& deps,
                                  const ProgressCallback& progress, const std::stop_token& stop,
                                  std::chrono::seconds settle = kInboxSettle);

// Moods and story parts by the AI (validated against config, at most 3 tries), or by rules.
struct TagResult {
    MusicTags tags;
    std::optional<models::GeneratedBy> generated_by;  // set when the AI answered
    std::string problem;                              // why the rules were used
};
TagResult tag_song(const models::MusicTrack& track, const Config& config, const LlmProviderFactory& llm,
                   const std::stop_token& stop);

// Tags one song again (the AI may overrule the user's moods: the user asked for it).
Result<models::MusicTrack> retag_track(const Paths& paths, const Config& config, const LlmProviderFactory& llm,
                                       const std::string& id, const std::stop_token& stop);

// "Saran lagu yang perlu dicari", saved in music/saran_lagu.json.
Result<models::SongSearchList> suggest_songs(const Paths& paths, const Config& config, const LlmProviderFactory& llm,
                                             const std::stop_token& stop);
Result<std::optional<models::SongSearchList>> load_song_search(const Paths& paths);

// User edits: title, artist, moods, story_parts, vocal (true/false/null), source,
// source_name, license, source_url, credit. Unknown keys are refused.
Result<models::MusicTrack> update_track(const Paths& paths, const Config& config, const std::string& id,
                                        const nlohmann::json& changes);

// Stores a proof file next to the song as <id>.lisensi.<ext> (replacing an older one).
Result<models::MusicTrack> save_proof(const Paths& paths, const std::string& id, const std::string& file_name,
                                      std::string_view bytes);
Result<models::MusicTrack> copy_proof(const Paths& paths, const std::string& id, const std::filesystem::path& source);

// An uploaded song goes into the inbox under a safe, unique name; returns that name.
Result<std::string> save_to_inbox(const Paths& paths, const std::string& file_name, std::string_view bytes);

}  // namespace tc
