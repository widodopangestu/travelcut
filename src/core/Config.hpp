#pragma once

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Embedded.hpp"
#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"

namespace tc {

struct ToolsConfig {
    std::string ffmpeg{"ffmpeg"};
    std::string ffprobe{"ffprobe"};
    std::string magick{"magick"};
};
TC_DEFINE_JSON(ToolsConfig, ffmpeg, ffprobe, magick)

struct OllamaConfig {
    std::string url{"http://127.0.0.1:11434"};
    int timeout_s{300};
    int num_ctx{12288};
};
TC_DEFINE_JSON(OllamaConfig, url, timeout_s, num_ctx)

struct WhisperConfig {
    std::string model;
    std::string language{"id"};
    int threads{0};
};
TC_DEFINE_JSON(WhisperConfig, model, language, threads)

struct LlmConfig {
    std::string premium_provider{"manual"};
    std::string fallback;
    bool anonymize_names{true};
    std::map<std::string, std::string> routing;
};
TC_DEFINE_JSON(LlmConfig, premium_provider, fallback, anonymize_names, routing)

struct RenderConfig {
    std::string encoder{"auto"};
    bool burn_subtitles{false};  // false: only the .srt next to the video (upload it to YouTube)
    double transition_s{0.5};    // cross-fade between story sections; 0 = hard cut
};
TC_DEFINE_JSON(RenderConfig, encoder, burn_subtitles, transition_s)

// Shorts: the person detector that keeps people in a 9:16 crop. Files in <DATA>/models; when
// the model is missing the crop stays in the middle.
struct ShortsConfig {
    std::string person_model{"ssd_mobilenet_v1_coco_2017_11_17.pb"};
    std::string person_model_config{"ssd_mobilenet_v1_coco_2017_11_17.pbtxt"};
    int person_class_id{1};  // "person" in the COCO labels of the model
    double min_confidence{0.5};
};
TC_DEFINE_JSON(ShortsConfig, person_model, person_model_config, person_class_id, min_confidence)

// The content rhythm (Fase 10): one long video every cycle, uploaded on a fixed weekday.
struct CalendarConfig {
    int cycle_days{14};                      // 7, 14, 21 or 28
    int upload_weekday{6};                   // 0 = Minggu ... 6 = Sabtu
    std::optional<std::string> cycle_start;  // one upload day (YYYY-MM-DD) to align the cycle
    int long_videos_per_cycle{1};
    int shorts_per_cycle{3};
    int yearly_target{26};
    int min_bank{2};             // gentle reminder below this many finished videos
    int stale_footage_days{21};  // gentle reminder when footage waits longer
    int review_every_days{90};
    double target_hours_per_video{4.0};
};
TC_DEFINE_JSON(CalendarConfig, cycle_days, upload_weekday, cycle_start, long_videos_per_cycle, shorts_per_cycle,
               yearly_target, min_bank, stale_footage_days, review_every_days, target_hours_per_video)

// One mood of the Bank Musik (Fase 11): a fixed list the AI and the edit plan choose from.
struct MusicMood {
    std::string id;
    std::string label;
    int bpm_min{0};
    int bpm_max{0};
    std::string hint;                 // instruments and feeling, for tagging and search suggestions
    std::vector<std::string> search;  // search words for the music sites (English)
};
TC_DEFINE_JSON(MusicMood, id, label, bpm_min, bpm_max, hint, search)

struct StoryPart {
    std::string id;
    std::string label;
    std::vector<std::string> sections;  // section ids of the formats that belong to this part
};
TC_DEFINE_JSON(StoryPart, id, label, sections)

struct MusicConfig {
    int min_tracks_per_mood{3};  // fewer usable songs: the mood shows up in "Saran lagu"
    std::vector<MusicMood> moods;
    std::vector<StoryPart> story_parts;
};
TC_DEFINE_JSON(MusicConfig, min_tracks_per_mood, moods, story_parts)

struct ServerConfig {
    int port{8080};
    bool lan{false};
};
TC_DEFINE_JSON(ServerConfig, port, lan)

struct Config {
    int schema_version{1};
    ToolsConfig tools;
    OllamaConfig ollama;
    WhisperConfig whisper;
    LlmConfig llm;
    RenderConfig render;
    ServerConfig server;
    ShortsConfig shorts;
    CalendarConfig calendar;
    MusicConfig music;

    // Ollama models referenced by routing and fallback, without the "ollama:" prefix, sorted.
    [[nodiscard]] std::vector<std::string> ollama_models() const;
};
TC_DEFINE_JSON(Config, schema_version, tools, ollama, whisper, llm, render, server, shorts, calendar, music)

struct StyleColors {
    std::string primary;
    std::string accent;
    std::string text;
};
TC_DEFINE_JSON(StyleColors, primary, accent, text)

struct StyleFonts {
    std::string title;
    std::string body;
};
TC_DEFINE_JSON(StyleFonts, title, body)

struct StyleThumbnail {
    int max_words{4};
};
TC_DEFINE_JSON(StyleThumbnail, max_words)

struct StyleSubtitles {
    int max_chars_per_line{42};
    int max_lines{2};
};
TC_DEFINE_JSON(StyleSubtitles, max_chars_per_line, max_lines)

struct StyleLocationText {
    double duration_s{4.0};
};
TC_DEFINE_JSON(StyleLocationText, duration_s)

struct Style {
    int schema_version{1};
    std::string channel_name;
    std::string tone;
    StyleColors colors;
    StyleFonts fonts;
    StyleThumbnail thumbnail;
    StyleSubtitles subtitles;
    StyleLocationText location_text;
};
TC_DEFINE_JSON(Style, schema_version, channel_name, tone, colors, fonts, thumbnail, subtitles, location_text)

inline constexpr int kConfigVersion = 1;
inline constexpr int kStyleVersion = 1;

// Loads a YAML settings file: the embedded default (defaults/<file_name>) is merged with the
// user's copy at `user_file` (missing file = defaults only), then validated against
// schemas/<kind>.schema.json.
Result<nlohmann::json> load_settings_json(const std::filesystem::path& user_file, std::string_view kind,
                                          std::string_view default_file_name, int current_version,
                                          std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// Routes are "premium" or "ollama:<model>"; tasks that send pictures are never premium.
Result<void> validate_llm_config(const LlmConfig& llm);

Result<Config> load_config(const std::filesystem::path& user_file,
                           std::span<const EmbeddedFile> defaults = embedded::defaults_files());
Result<Style> load_style(const std::filesystem::path& user_file,
                         std::span<const EmbeddedFile> defaults = embedded::defaults_files());

}  // namespace tc
