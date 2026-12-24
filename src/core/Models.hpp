#pragma once

// Data models for every JSON file in work/<project>/ (see "File hasil kerja" in docs/DESIGN.md).
// Each top-level document carries schema_version and has a schema in schemas/<kind>.schema.json.
// Enum values are Indonesian identifiers because they appear in files the user may read.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/JsonHelpers.hpp"

namespace tc::models {

// ---------------------------------------------------------------- shared

struct GeneratedBy {
    std::string provider;  // "ollama", "manual", ...
    std::string model;
    std::string prompt;  // prompts/<prompt>.md
    int prompt_version{0};
};
TC_DEFINE_JSON(GeneratedBy, provider, model, prompt, prompt_version)

enum class Theme { Beach, Mountain, Other };
NLOHMANN_JSON_SERIALIZE_ENUM(Theme,
                             {{Theme::Beach, "pantai"}, {Theme::Mountain, "pegunungan"}, {Theme::Other, "lainnya"}})

enum class TripType { FullShoot, Casual };
NLOHMANN_JSON_SERIALIZE_ENUM(TripType, {{TripType::FullShoot, "syuting_penuh"}, {TripType::Casual, "santai"}})

enum class ShotCategory {
    Establishing,
    Detail,
    Reaction,
    TalkingHead,
    Travel,
    Food,
    Transition,
    Timelapse,
    Drone,
    Closing
};
NLOHMANN_JSON_SERIALIZE_ENUM(ShotCategory, {{ShotCategory::Establishing, "establishing"},
                                            {ShotCategory::Detail, "detail"},
                                            {ShotCategory::Reaction, "reaksi"},
                                            {ShotCategory::TalkingHead, "bicara_ke_kamera"},
                                            {ShotCategory::Travel, "perjalanan"},
                                            {ShotCategory::Food, "kuliner"},
                                            {ShotCategory::Transition, "transisi"},
                                            {ShotCategory::Timelapse, "timelapse"},
                                            {ShotCategory::Drone, "drone"},
                                            {ShotCategory::Closing, "penutup"}})

// ---------------------------------------------------------------- project.json

enum class ProjectStatus { Planned, Recorded, Edited, ReadyToUpload, Scheduled, Published };
NLOHMANN_JSON_SERIALIZE_ENUM(ProjectStatus, {{ProjectStatus::Planned, "rencana"},
                                             {ProjectStatus::Recorded, "direkam"},
                                             {ProjectStatus::Edited, "diedit"},
                                             {ProjectStatus::ReadyToUpload, "siap_upload"},
                                             {ProjectStatus::Scheduled, "terjadwal"},
                                             {ProjectStatus::Published, "tayang"}})

struct Project {
    int schema_version{1};
    std::string id;
    std::string name;
    std::vector<std::string> input_dirs;  // read-only footage folders
    std::string format{"panduan_keluarga"};
    std::vector<std::string> extra_formats;  // e.g. "shorts"
    Theme theme{Theme::Other};
    TripType trip_type{TripType::FullShoot};
    ProjectStatus status{ProjectStatus::Planned};
    std::optional<std::string> trip_start;  // YYYY-MM-DD
    std::optional<std::string> trip_end;
    std::optional<std::string> upload_date;
    std::string created_at;
    std::map<std::string, double> camera_offsets_s;  // device -> clock offset in seconds
};
TC_DEFINE_JSON(Project, schema_version, id, name, input_dirs, format, extra_formats, theme, trip_type, status,
               trip_start, trip_end, upload_date, created_at, camera_offsets_s)

// ---------------------------------------------------------------- brief.json

struct FamilyMember {
    std::string name;
    std::string role;  // "Ayah", "Kakak", ... used for anonymisation
    std::optional<int> age;
};
TC_DEFINE_JSON(FamilyMember, name, role, age)

struct Brief {
    int schema_version{1};
    std::string destination;
    std::optional<std::string> location_id;
    std::string start_date;
    int days{1};
    std::vector<FamilyMember> members;
    std::vector<std::string> activities;
    std::vector<std::string> equipment;
    std::string location_notes;  // the only source of location facts for the LLM
    TripType trip_type{TripType::FullShoot};
    std::vector<std::string> subtypes;   // template sub-types, e.g. "curug"; empty = detect from the text
    std::optional<double> utc_offset_h;  // trip time zone: 7 WIB, 8 WITA, 9 WIT (default 7)
};
TC_DEFINE_JSON(Brief, schema_version, destination, location_id, start_date, days, members, activities, equipment,
               location_notes, trip_type, subtypes, utc_offset_h)

// ---------------------------------------------------------------- shotlist.json

enum class ShotPriority { Required, Good, Optional };
NLOHMANN_JSON_SERIALIZE_ENUM(ShotPriority, {{ShotPriority::Required, "wajib"},
                                            {ShotPriority::Good, "bagus"},
                                            {ShotPriority::Optional, "opsional"}})

enum class Orientation { Landscape, Portrait, Any };
NLOHMANN_JSON_SERIALIZE_ENUM(Orientation, {{Orientation::Landscape, "horizontal"},
                                           {Orientation::Portrait, "vertikal"},
                                           {Orientation::Any, "bebas"}})

enum class ShotStatus { Pending, Done, Retake };
NLOHMANN_JSON_SERIALIZE_ENUM(ShotStatus, {{ShotStatus::Pending, "belum"},
                                          {ShotStatus::Done, "sudah"},
                                          {ShotStatus::Retake, "perlu_ulang"}})

struct ShotItem {
    std::string id;
    int day{1};
    std::string story_section;
    ShotCategory category{ShotCategory::Establishing};
    ShotPriority priority{ShotPriority::Good};
    double min_duration_s{3.0};
    Orientation orientation{Orientation::Landscape};
    std::string description;
    std::string tips;
    ShotStatus status{ShotStatus::Pending};  // from the footage evaluation
    std::vector<std::string> matched_clips;
    bool checked{false};                    // ticked on location (mode Di Lokasi)
    std::optional<std::string> checked_at;  // when it was ticked or unticked
    std::optional<std::string> note;
    std::optional<std::string> updated_at;     // last change by the user (for sync conflicts)
    std::optional<std::string> template_item;  // template item id it came from
    std::optional<std::string> match_reason;   // why the evaluation chose this status
};
TC_DEFINE_JSON(ShotItem, id, day, story_section, category, priority, min_duration_s, orientation, description, tips,
               status, matched_clips, checked, checked_at, note, updated_at, template_item, match_reason)

// Sun times of one trip day at the brief's location ("HH:MM", local time); empty strings when
// the event does not happen that day.
struct DaySun {
    int day{1};
    std::string date;  // YYYY-MM-DD
    std::string sunrise;
    std::string sunset;
    std::string golden_morning;  // "05:12–05:58"
    std::string golden_evening;
    std::string blue_morning;
    std::string blue_evening;
};
TC_DEFINE_JSON(DaySun, day, date, sunrise, sunset, golden_morning, golden_evening, blue_morning, blue_evening)

struct ShotList {
    int schema_version{1};
    std::string template_id;
    std::vector<std::string> subtypes;
    int revision{0};  // +1 on every saved change; PUT and sync compare it
    std::optional<std::string> updated_at;
    std::optional<std::string> brief_hash;  // brief the list was made from
    std::vector<std::string> tech_tips;     // from the template, shown offline on location
    std::vector<std::string> safety;
    std::vector<std::string> warnings;
    std::vector<ShotItem> items;
    std::optional<GeneratedBy> generated_by;
    std::vector<DaySun> sun;  // from the location library coordinates (offline NOAA calculator)
    std::optional<std::string> location_name;
};
TC_DEFINE_JSON(ShotList, schema_version, template_id, subtypes, revision, updated_at, brief_hash, tech_tips, safety,
               warnings, items, generated_by, sun, location_name)

// ---------------------------------------------------------------- clips.json

struct GpsPoint {
    double lat{0.0};
    double lon{0.0};
};
TC_DEFINE_JSON(GpsPoint, lat, lon)

enum class TimeSource { Metadata, FileTime };
NLOHMANN_JSON_SERIALIZE_ENUM(TimeSource, {{TimeSource::Metadata, "metadata"}, {TimeSource::FileTime, "waktu_file"}})

struct Clip {
    std::string id;
    std::string source_path;  // original file in the read-only input folder
    std::string device;
    std::optional<std::string> recorded_at;  // from metadata (or the file time, see time_source)
    TimeSource time_source{TimeSource::Metadata};
    std::optional<std::string> recorded_at_corrected;  // after camera clock offset
    double duration_s{0.0};
    int width{0};
    int height{0};
    double fps{0.0};
    int rotation{0};
    bool has_audio{false};
    std::string video_codec;
    std::optional<GpsPoint> gps;
    std::optional<std::string> proxy_path;  // relative to work/<project>/
    std::uint64_t size_bytes{0};
};
TC_DEFINE_JSON(Clip, id, source_path, device, recorded_at, time_source, recorded_at_corrected, duration_s, width,
               height, fps, rotation, has_audio, video_codec, gps, proxy_path, size_bytes)

struct SkippedFile {
    std::string source_path;
    std::string reason;  // Indonesian, shown to the user
};
TC_DEFINE_JSON(SkippedFile, source_path, reason)

struct ClipList {
    int schema_version{1};
    std::vector<Clip> clips;  // chronological, after camera clock offsets
    std::vector<SkippedFile> skipped;
};
TC_DEFINE_JSON(ClipList, schema_version, clips, skipped)

// ---------------------------------------------------------------- transcript.json

struct Word {
    double start_s{0.0};
    double end_s{0.0};
    std::string text;
    double probability{0.0};
};
TC_DEFINE_JSON(Word, start_s, end_s, text, probability)

struct TranscriptSegment {
    double start_s{0.0};
    double end_s{0.0};
    std::string text;
    std::vector<Word> words;
};
TC_DEFINE_JSON(TranscriptSegment, start_s, end_s, text, words)

struct ClipTranscript {
    std::string clip_id;
    std::vector<TranscriptSegment> segments;
};
TC_DEFINE_JSON(ClipTranscript, clip_id, segments)

struct Transcript {
    int schema_version{1};
    std::string language{"id"};
    std::string model;
    std::vector<ClipTranscript> clips;
};
TC_DEFINE_JSON(Transcript, schema_version, language, model, clips)

// ---------------------------------------------------------------- scenes.json

enum class IssueType { Shaky, Blurry, TooDark, TooBright, Wind, Noise, AudioClipping, TooShort, Vertical };
NLOHMANN_JSON_SERIALIZE_ENUM(IssueType, {{IssueType::Shaky, "goyang"},
                                         {IssueType::Blurry, "blur"},
                                         {IssueType::TooDark, "terlalu_gelap"},
                                         {IssueType::TooBright, "terlalu_terang"},
                                         {IssueType::Wind, "angin"},
                                         {IssueType::Noise, "bising"},
                                         {IssueType::AudioClipping, "audio_pecah"},
                                         {IssueType::TooShort, "terlalu_pendek"},
                                         {IssueType::Vertical, "vertikal"}})

enum class IssueSeverity { Minor, Major };
NLOHMANN_JSON_SERIALIZE_ENUM(IssueSeverity, {{IssueSeverity::Minor, "ringan"}, {IssueSeverity::Major, "berat"}})

struct QualityIssue {
    IssueType type{IssueType::Shaky};
    IssueSeverity severity{IssueSeverity::Minor};
    double value{0.0};  // raw measurement, e.g. Laplacian variance
    std::string detail;
};
TC_DEFINE_JSON(QualityIssue, type, severity, value, detail)

struct Keyframe {
    double time_s{0.0};
    std::string path;       // relative to work/<project>/
    double sharpness{0.0};  // variance of the Laplacian at analysis size
    bool blurry{false};     // blurry keyframes are never sent to the LLM
};
TC_DEFINE_JSON(Keyframe, time_s, path, sharpness, blurry)

struct SceneScores {
    double beauty{0.0};  // 0..10
    double family{0.0};
    double moment{0.0};
};
TC_DEFINE_JSON(SceneScores, beauty, family, moment)

struct Scene {
    std::string id;
    std::string clip_id;
    double start_s{0.0};
    double end_s{0.0};
    std::vector<Keyframe> keyframes;
    std::string description;
    std::optional<ShotCategory> category;
    std::optional<SceneScores> scores;
    std::vector<QualityIssue> issues;
    bool starred{false};
};
TC_DEFINE_JSON(Scene, id, clip_id, start_s, end_s, keyframes, description, category, scores, issues, starred)

struct SceneList {
    int schema_version{1};
    std::vector<Scene> scenes;
    std::optional<GeneratedBy> generated_by;
};
TC_DEFINE_JSON(SceneList, schema_version, scenes, generated_by)

// ---------------------------------------------------------------- gap_report.json

struct RetakeItem {
    std::string item_id;
    std::string reason;
};
TC_DEFINE_JSON(RetakeItem, item_id, reason)

struct CategoryStat {
    int count{0};
    double seconds{0.0};
};
TC_DEFINE_JSON(CategoryStat, count, seconds)

struct GapReport {
    int schema_version{1};
    std::string created_at;
    std::optional<int> shotlist_revision;
    std::vector<int> days_with_footage;
    std::optional<int> next_day;  // the day "saran untuk besok" is for; absent after the last day
    std::string summary;
    std::vector<std::string> fulfilled;  // shot item ids
    std::vector<RetakeItem> retake;
    std::vector<std::string> missing;            // days already recorded, no usable footage
    std::vector<std::string> upcoming;           // days not recorded yet
    std::vector<std::string> checked_not_found;  // ticked on location, not found in the footage
    std::vector<std::string> imbalance;
    std::map<std::string, CategoryStat> stats;  // shot category -> usable scenes
    std::vector<std::string> suggestions;
    std::optional<GeneratedBy> generated_by;  // set when the suggestions came from the LLM
};
TC_DEFINE_JSON(GapReport, schema_version, created_at, shotlist_revision, days_with_footage, next_day, summary,
               fulfilled, retake, missing, upcoming, checked_not_found, imbalance, stats, suggestions, generated_by)

// ---------------------------------------------------------------- edit_plan.<format>.json

enum class SegmentKind { Clip, Narration };
NLOHMANN_JSON_SERIALIZE_ENUM(SegmentKind, {{SegmentKind::Clip, "klip"}, {SegmentKind::Narration, "narasi"}})

struct Segment {
    std::string id;
    SegmentKind kind{SegmentKind::Clip};
    std::string clip_id;
    double start_s{0.0};
    double end_s{0.0};
    std::string reason;
    std::optional<std::string> location_text;
    // Narration segments (Fase 13): the recorded voice; the picture is clip_id start_s..end_s.
    std::optional<std::string> narration_id;
};
TC_DEFINE_JSON(Segment, id, kind, clip_id, start_s, end_s, reason, location_text, narration_id)

struct PlanSection {
    std::string id;
    std::string title;
    std::string chapter_title;
    std::string music_mood;
    std::vector<Segment> segments;
};
TC_DEFINE_JSON(PlanSection, id, title, chapter_title, music_mood, segments)

struct EditPlan {
    int schema_version{1};
    std::string format;  // video output id: the format id, or "<format>-<n>" for Shorts
    double target_duration_s{0.0};
    double end_screen_s{20.0};
    std::vector<PlanSection> sections;
    std::optional<GeneratedBy> generated_by;
    std::optional<std::string> title;  // Shorts: suggested title for the upload
};
TC_DEFINE_JSON(EditPlan, schema_version, format, target_duration_s, end_screen_s, sections, generated_by, title)

// ---------------------------------------------------------------- clip_summaries.json

struct ClipHighlight {
    double start_s{0.0};
    double end_s{0.0};
    std::string why;
};
TC_DEFINE_JSON(ClipHighlight, start_s, end_s, why)

// Map step of the plan stage: what one clip is about, from its scenes and speech.
struct ClipSummary {
    std::string clip_id;
    std::string summary;
    std::string suggested_section;
    std::vector<ClipHighlight> highlights;
};
TC_DEFINE_JSON(ClipSummary, clip_id, summary, suggested_section, highlights)

struct ClipSummaryList {
    int schema_version{1};
    std::string format;
    std::vector<ClipSummary> clips;
    std::optional<GeneratedBy> generated_by;
};
TC_DEFINE_JSON(ClipSummaryList, schema_version, format, clips, generated_by)

// ---------------------------------------------------------------- music.json

struct MusicCue {
    std::string section_id;
    std::string track_id;
    double start_offset_s{0.0};
    double volume_db{-18.0};
    double ducking_db{-10.0};
};
TC_DEFINE_JSON(MusicCue, section_id, track_id, start_offset_s, volume_db, ducking_db)

struct MusicPlan {
    int schema_version{1};
    std::string format;     // edit plan this music belongs to (empty in files from before Fase 5)
    std::string plan_hash;  // fingerprint of that plan; a changed plan means picking again
    std::vector<MusicCue> cues;
    std::vector<std::string> warnings;
};
TC_DEFINE_JSON(MusicPlan, schema_version, format, plan_hash, cues, warnings)

// ---------------------------------------------------------------- music/music_library.json (global)

// Measured without AI when a song is imported (Bank Musik, Fase 11).
struct MusicAnalysis {
    std::optional<double> bpm;     // empty when no steady beat was found
    double bpm_confidence{0.0};    // 0..1
    double energy{0.0};            // 0 (quiet, sparse) .. 1 (loud, dense)
    double energy_variation{0.0};  // 0 (even) .. 1 (big build-ups and drops)
    std::optional<double> loudness_lufs;
    std::optional<double> true_peak_db;
    double vocal_score{0.0};       // 0..1, a rough guess
    double start_s{0.0};           // good point to start (after leading silence)
    double end_s{0.0};             // good point to end or fade out (before trailing silence)
    std::vector<double> waveform;  // peaks 0..1 for the player
};
TC_DEFINE_JSON(MusicAnalysis, bpm, bpm_confidence, energy, energy_variation, loudness_lufs, true_peak_db, vocal_score,
               start_s, end_s, waveform)

enum class MusicSource { None, YoutubeAudioLibrary, Ncs, Pixabay, Fma, Incompetech, Other };
NLOHMANN_JSON_SERIALIZE_ENUM(MusicSource, {{MusicSource::None, ""},
                                           {MusicSource::YoutubeAudioLibrary, "youtube_audio_library"},
                                           {MusicSource::Ncs, "ncs"},
                                           {MusicSource::Pixabay, "pixabay"},
                                           {MusicSource::Fma, "fma"},
                                           {MusicSource::Incompetech, "incompetech"},
                                           {MusicSource::Other, "lainnya"}})

// Who set the moods: the AI, the fallback rules (no AI), or the user (never overwritten).
enum class TagOrigin { Rules, Ai, User };
NLOHMANN_JSON_SERIALIZE_ENUM(TagOrigin,
                             {{TagOrigin::Rules, "aturan"}, {TagOrigin::Ai, "ai"}, {TagOrigin::User, "pengguna"}})

struct MusicTrack {
    std::string id;
    std::string file;  // relative to music/library/ (or an absolute path)
    std::string title;
    std::string artist;
    std::vector<std::string> moods;        // from config music.moods
    std::vector<std::string> story_parts;  // from config music.story_parts
    std::string mood_reason;               // short, Indonesian
    std::optional<TagOrigin> moods_by;
    std::optional<GeneratedBy> tagged_by;
    std::optional<double> bpm;
    double duration_s{0.0};
    std::optional<bool> vocal;  // user's answer; otherwise analysis.vocal_score
    std::optional<MusicAnalysis> analysis;
    // License (all required before a song can be used, Fase 11).
    MusicSource source{MusicSource::None};
    std::string source_name;  // name of the site when source is "lainnya"
    std::string license;      // e.g. "CC BY 4.0", "YouTube Audio Library"
    std::string source_url;   // page the song was downloaded from
    std::string proof_file;   // screenshot or license file, relative to music/library/
    std::string credit;       // credit line for the description
    std::string sha256;       // to notice the same song twice
    std::string added_at;     // ISO 8601
};
TC_DEFINE_JSON(MusicTrack, id, file, title, artist, moods, story_parts, mood_reason, moods_by, tagged_by, bpm,
               duration_s, vocal, analysis, source, source_name, license, source_url, proof_file, credit, sha256,
               added_at)

struct MusicLibrary {
    int schema_version{2};
    std::vector<MusicTrack> tracks;
};
TC_DEFINE_JSON(MusicLibrary, schema_version, tracks)

// ---------------------------------------------------------------- music/saran_lagu.json (global)

struct SongSearch {
    std::string mood;
    int bpm_min{0};
    int bpm_max{0};
    std::vector<std::string> instruments;
    std::vector<std::string> keywords;  // search words for the music sites (often English)
    std::vector<MusicSource> sources;   // where to look
    std::string note;                   // short, Indonesian
};
TC_DEFINE_JSON(SongSearch, mood, bpm_min, bpm_max, instruments, keywords, sources, note)

struct SongSearchList {
    int schema_version{1};
    std::string created_at;
    TagOrigin made_by{TagOrigin::Rules};  // ai or aturan
    std::optional<GeneratedBy> generated_by;
    std::vector<SongSearch> items;
};
TC_DEFINE_JSON(SongSearchList, schema_version, created_at, made_by, generated_by, items)

// ---------------------------------------------------------------- data/music_history.json (global)

struct MusicUse {
    std::string project;
    std::string format;
    std::string track_id;
    std::string used_at;  // ISO 8601
};
TC_DEFINE_JSON(MusicUse, project, format, track_id, used_at)

struct MusicHistory {
    int schema_version{1};
    std::vector<MusicUse> uses;  // oldest first
};
TC_DEFINE_JSON(MusicHistory, schema_version, uses)

// ---------------------------------------------------------------- render.<format>[.preview].json

struct RenderedSection {
    std::string id;
    std::string chapter_title;
    double start_s{0.0};  // in the rendered video
    double end_s{0.0};
};
TC_DEFINE_JSON(RenderedSection, id, chapter_title, start_s, end_s)

struct RenderedSegment {
    std::string id;
    std::string clip_id;
    double start_s{0.0};  // in the rendered video
    double end_s{0.0};
};
TC_DEFINE_JSON(RenderedSegment, id, clip_id, start_s, end_s)

struct Loudness {
    double integrated_lufs{0.0};
    double true_peak_db{0.0};
    double lra{0.0};
};
TC_DEFINE_JSON(Loudness, integrated_lufs, true_peak_db, lra)

// What the render stage produced; the metadata stage takes chapter times from here.
// Where text was burned into the video, in output pixels and output time (for the safe-area check).
struct TextPlacement {
    std::string kind;  // "teks_lokasi"
    std::string text;
    double from_s{0.0};
    double to_s{0.0};
    int x{0};
    int y{0};
    int width{0};
    int height{0};
    int lines{1};
};
TC_DEFINE_JSON(TextPlacement, kind, text, from_s, to_s, x, y, width, height, lines)

struct RenderInfo {
    int schema_version{1};
    std::string format;
    bool preview{false};
    std::string output;  // relative to work/<project>/
    std::optional<std::string> subtitles;
    bool subtitles_burned{false};
    double duration_s{0.0};
    int width{0};
    int height{0};
    double fps{0.0};
    std::string encoder;
    std::string plan_hash;  // edit plan this render was made from
    std::string input_hash;
    std::string rendered_at;
    std::vector<RenderedSection> sections;
    std::vector<RenderedSegment> segments;
    std::optional<Loudness> loudness;
    double end_screen_s{0.0};  // length of the end-screen background at the end (since Fase 6B)
    std::vector<TextPlacement> overlays;
    std::vector<std::string> warnings;
};
TC_DEFINE_JSON(RenderInfo, schema_version, format, preview, output, subtitles, subtitles_burned, duration_s, width,
               height, fps, encoder, plan_hash, input_hash, rendered_at, sections, segments, loudness, end_screen_s,
               overlays, warnings)

// ---------------------------------------------------------------- youtube.json

struct Chapter {
    double time_s{0.0};
    std::string title;
};
TC_DEFINE_JSON(Chapter, time_s, title)

struct YoutubeMetadata {
    int schema_version{1};
    std::string format;     // since Fase 6
    std::string plan_hash;  // edit plan these chapters belong to
    std::vector<std::string> titles;
    std::string description;  // complete: text, chapters, music credits
    std::vector<std::string> tags;
    std::vector<Chapter> chapters;
    std::string music_credits;
    std::vector<std::string> warnings;
    std::optional<GeneratedBy> generated_by;
};
TC_DEFINE_JSON(YoutubeMetadata, schema_version, format, plan_hash, titles, description, tags, chapters, music_credits,
               warnings, generated_by)

// ---------------------------------------------------------------- thumbnails.json

struct Box {
    int x{0};
    int y{0};
    int width{0};
    int height{0};
};
TC_DEFINE_JSON(Box, x, y, width, height)

struct Thumbnail {
    std::string file;  // relative to work/<project>/
    std::string clip_id;
    double time_s{0.0};
    std::string text;
    std::string layout;
    std::optional<Box> text_box;  // where the text ended up (since Fase 6B)
};
TC_DEFINE_JSON(Thumbnail, file, clip_id, time_s, text, layout, text_box)

// Which channel brand a thumbnail set was made with (since Fase 13).
struct BrandUse {
    std::string font;  // font file in brand/fonts/, "" = default font
    bool logo{false};
};
TC_DEFINE_JSON(BrandUse, font, logo)

struct ThumbnailSet {
    int schema_version{1};
    std::string format;
    std::string plan_hash;
    std::vector<Thumbnail> items;
    std::vector<std::string> warnings;
    std::optional<GeneratedBy> generated_by;
    std::optional<BrandUse> brand;
};
TC_DEFINE_JSON(ThumbnailSet, schema_version, format, plan_hash, items, warnings, generated_by, brand)

// ---------------------------------------------------------------- narration.json

enum class NarrationSlot { Intro, CostRecap, Closing, Other };
NLOHMANN_JSON_SERIALIZE_ENUM(NarrationSlot, {{NarrationSlot::Intro, "intro"},
                                             {NarrationSlot::CostRecap, "rekap_biaya"},
                                             {NarrationSlot::Closing, "penutup"},
                                             {NarrationSlot::Other, "lainnya"}})

enum class NoiseFilter { Afftdn, Arnndn, None };
NLOHMANN_JSON_SERIALIZE_ENUM(NoiseFilter, {{NoiseFilter::Afftdn, "afftdn"},
                                           {NoiseFilter::Arnndn, "arnndn"},
                                           {NoiseFilter::None, "tanpa"}})

// One recorded voiceover. Files are relative to work/<project>/.
struct NarrationTake {
    std::string id;  // "intro-1"
    NarrationSlot slot{NarrationSlot::Other};
    std::string label;
    std::string raw_file;        // as recorded: "narration/intro-1.raw.webm"
    std::string processed_file;  // noise reduced, level matched: "narration/intro-1.wav"
    NoiseFilter noise_filter{NoiseFilter::Afftdn};
    double duration_s{0.0};
    double loudness_lufs{0.0};  // of the processed file
    double target_lufs{0.0};
    std::string created_at;
};
TC_DEFINE_JSON(NarrationTake, id, slot, label, raw_file, processed_file, noise_filter, duration_s, loudness_lufs,
               target_lufs, created_at)

struct NarrationList {
    int schema_version{1};
    std::optional<double> reference_lufs;  // speech level of the project's clips, measured once
    std::vector<NarrationTake> takes;
};
TC_DEFINE_JSON(NarrationList, schema_version, reference_lufs, takes)

// ---------------------------------------------------------------- color_match.json

// Colour of one camera's footage (mean and spread per RGB channel, 0-255, from keyframes) and
// the per-channel correction towards the reference camera: out = gain * in + offset.
struct DeviceColor {
    std::string device;  // as in clips.json ("" = unknown camera)
    int clips{0};
    double footage_s{0.0};
    int frames{0};
    std::vector<double> mean;  // R, G, B
    std::vector<double> stddev;
    std::vector<double> gain{1.0, 1.0, 1.0};
    std::vector<double> offset{0.0, 0.0, 0.0};
};
TC_DEFINE_JSON(DeviceColor, device, clips, footage_s, frames, mean, stddev, gain, offset)

struct ColorMatch {
    int schema_version{1};
    bool enabled{true};
    std::string reference_device;
    bool reference_chosen{false};  // picked by the user, kept when measuring again
    std::vector<DeviceColor> devices;
    std::string measured_at;
    std::string keyframes_hash;  // the keyframes the profiles were measured from
};
TC_DEFINE_JSON(ColorMatch, schema_version, enabled, reference_device, reference_chosen, devices, measured_at,
               keyframes_hash)

// ---------------------------------------------------------------- quality_report.json

enum class FindingLevel { Green, Yellow, Red, NotApplicable };
NLOHMANN_JSON_SERIALIZE_ENUM(FindingLevel, {{FindingLevel::Green, "hijau"},
                                            {FindingLevel::Yellow, "kuning"},
                                            {FindingLevel::Red, "merah"},
                                            {FindingLevel::NotApplicable, "belum_berlaku"}})

struct Finding {
    std::string rule;
    FindingLevel level{FindingLevel::Green};
    std::string message;
    std::optional<double> time_s;
    std::optional<std::string> section_id;
    std::string fix;  // what to do about it (since Fase 6B)
};
TC_DEFINE_JSON(Finding, rule, level, message, time_s, section_id, fix)

struct QualityReport {
    int schema_version{1};
    std::string created_at;
    std::string render_path;
    std::string format;  // since Fase 6B
    bool preview{false};
    std::string rendered_at;  // of the checked render: a newer render makes the report stale
    std::vector<Finding> findings;
};
TC_DEFINE_JSON(QualityReport, schema_version, created_at, render_path, format, preview, rendered_at, findings)

// ---------------------------------------------------------------- backup.json

struct BackupFile {
    std::string relative_path;
    std::uint64_t size_bytes{0};
    std::string sha256;
};
TC_DEFINE_JSON(BackupFile, relative_path, size_bytes, sha256)

struct BackupCopy {
    std::string target_dir;
    std::string created_at;
    std::optional<std::string> verified_at;
    std::vector<BackupFile> files;
};
TC_DEFINE_JSON(BackupCopy, target_dir, created_at, verified_at, files)

struct BackupStatus {
    int schema_version{1};
    std::vector<BackupCopy> copies;
};
TC_DEFINE_JSON(BackupStatus, schema_version, copies)

// ---------------------------------------------------------------- worklog.json

enum class RunStatus { Ok, Failed, Cancelled, Waiting };
NLOHMANN_JSON_SERIALIZE_ENUM(RunStatus, {{RunStatus::Ok, "berhasil"},
                                         {RunStatus::Failed, "gagal"},
                                         {RunStatus::Cancelled, "dibatalkan"},
                                         {RunStatus::Waiting, "menunggu_jawaban"}})

struct StageRun {
    std::string stage;
    std::string started_at;
    double duration_s{0.0};
    RunStatus status{RunStatus::Ok};
};
TC_DEFINE_JSON(StageRun, stage, started_at, duration_s, status)

// manual: typed in by the user (CLI or form); otomatis: active time measured by the web app.
enum class WorkSource { Manual, Auto };
NLOHMANN_JSON_SERIALIZE_ENUM(WorkSource, {{WorkSource::Manual, "manual"}, {WorkSource::Auto, "otomatis"}})

struct ManualWork {
    std::string step;
    double minutes{0.0};
    std::string date;
    std::string note;
    std::optional<WorkSource> source;  // absent: manual (files before Fase 10)
};
TC_DEFINE_JSON(ManualWork, step, minutes, date, note, source)

struct WorkLog {
    int schema_version{1};
    std::vector<StageRun> stage_runs;
    std::vector<ManualWork> manual;
};
TC_DEFINE_JSON(WorkLog, schema_version, stage_runs, manual)

// ---------------------------------------------------------------- costs.json

enum class CostCategory { Transport, Ticket, Food, Lodging, Other };
NLOHMANN_JSON_SERIALIZE_ENUM(CostCategory, {{CostCategory::Transport, "transportasi"},
                                            {CostCategory::Ticket, "tiket"},
                                            {CostCategory::Food, "makan"},
                                            {CostCategory::Lodging, "penginapan"},
                                            {CostCategory::Other, "lainnya"}})

struct CostItem {
    CostCategory category{CostCategory::Other};
    std::string description;
    std::int64_t amount{0};  // whole currency units
    std::optional<int> people;
};
TC_DEFINE_JSON(CostItem, category, description, amount, people)

struct Costs {
    int schema_version{1};
    std::string currency{"IDR"};
    std::vector<CostItem> items;
    std::optional<int> people;  // how many people the total is for (shown on the card)
    std::string note;           // e.g. "Harga Juli 2026"
    bool show_card{true};
    std::optional<std::string> updated_at;
};
TC_DEFINE_JSON(Costs, schema_version, currency, items, people, note, show_card, updated_at)

// ---------------------------------------------------------------- kids_rating.json

struct KidScores {
    int fun{3};  // 1..5
    int food{3};
    int scenery{3};
    int tiredness{3};
};
TC_DEFINE_JSON(KidScores, fun, food, scenery, tiredness)

struct KidRating {
    std::string role;  // never the child's real name
    std::optional<int> age;
    KidScores scores;
    std::string quote;
};
TC_DEFINE_JSON(KidRating, role, age, scores, quote)

struct KidsRating {
    int schema_version{1};
    std::vector<KidRating> kids;
    bool show_card{true};
    std::optional<std::string> updated_at;
};
TC_DEFINE_JSON(KidsRating, schema_version, kids, show_card, updated_at)

// ---------------------------------------------------------------- <DATA>/data/locations.json

// A favourite place in the location library. Everything is typed in by the user; nothing is
// looked up or generated.
struct Location {
    std::string id;
    std::string name;
    Theme theme{Theme::Other};
    std::string subtype;
    std::string region;  // town or area
    std::optional<double> latitude;
    std::optional<double> longitude;
    std::string travel_time;  // free text, e.g. "2 jam dari rumah"
    std::string ticket;       // free text, as noted by the user
    std::vector<std::string> facilities;
    bool child_friendly{false};
    bool stroller{false};
    std::string safety_notes;
    std::string weather_notes;         // filled in by hand (weather, waves)
    std::optional<double> kids_score;  // 1..5
    std::string notes;
    std::vector<std::string> projects;  // project ids filmed here
    std::optional<std::string> updated_at;
};
TC_DEFINE_JSON(Location, id, name, theme, subtype, region, latitude, longitude, travel_time, ticket, facilities,
               child_friendly, stroller, safety_notes, weather_notes, kids_score, notes, projects, updated_at)

struct LocationLibrary {
    int schema_version{1};
    std::vector<Location> locations;
};
TC_DEFINE_JSON(LocationLibrary, schema_version, locations)

// ---------------------------------------------------------------- jobs.json

// Waiting: a Claude task (paste mode) needs an answer; the job continues once it is given.
enum class JobStatus { Queued, Running, Done, Failed, Cancelled, Waiting };
NLOHMANN_JSON_SERIALIZE_ENUM(JobStatus, {{JobStatus::Queued, "antri"},
                                         {JobStatus::Running, "berjalan"},
                                         {JobStatus::Done, "selesai"},
                                         {JobStatus::Failed, "gagal"},
                                         {JobStatus::Cancelled, "dibatalkan"},
                                         {JobStatus::Waiting, "menunggu_jawaban"}})

// A unit of heavy work run by the server's JobManager, one at a time. `stage` is a pipeline
// stage (the pipeline runs up to and including it), "semua" (whole pipeline) or "backup".
struct Job {
    std::string id;
    std::string project;
    std::string stage;
    JobStatus status{JobStatus::Queued};
    std::string created_at;
    std::optional<std::string> started_at;
    std::optional<std::string> finished_at;
    double percent{0.0};
    std::string message;
    std::string current_stage;          // stage running right now (for "semua")
    bool rerun{false};                  // run `stage` again even if it is complete (--from)
    bool preview{false};                // render / check the preview instead of the final video
    std::optional<std::string> format;  // video format; empty = the project's format
    std::optional<std::string> target;  // backup: destination folder
    bool verify{false};                 // backup: hash every recorded copy again
    bool no_ai{false};                  // shotlist / evaluasi: rule-based only, no LLM
    std::optional<std::string> error_detail;
};
TC_DEFINE_JSON(Job, id, project, stage, status, created_at, started_at, finished_at, percent, message, current_stage,
               rerun, preview, format, target, verify, no_ai, error_detail)

struct JobList {
    int schema_version{1};
    std::vector<Job> jobs;
};
TC_DEFINE_JSON(JobList, schema_version, jobs)

// ---------------------------------------------------------------- feedback.json (Fase 15 API)

enum class FeedbackRating { Like, Dislike };
NLOHMANN_JSON_SERIALIZE_ENUM(FeedbackRating, {{FeedbackRating::Like, "suka"}, {FeedbackRating::Dislike, "tidak_suka"}})

// The user's opinion of one AI result: target is rencana_edit, shot_list, judul, thumbnail,
// metadata or laporan_kekurangan.
struct FeedbackEntry {
    std::string id;
    std::string target;
    FeedbackRating rating{FeedbackRating::Like};
    std::string note;
    std::string created_at;
    std::optional<std::string> format;
    std::optional<std::string> prompt_version;
    std::optional<std::string> model;
};
TC_DEFINE_JSON(FeedbackEntry, id, target, rating, note, created_at, format, prompt_version, model)

struct FeedbackList {
    int schema_version{1};
    std::vector<FeedbackEntry> items;
};
TC_DEFINE_JSON(FeedbackList, schema_version, items)

// ---------------------------------------------------------------- data/fewshot/<prompt>.json

// A result the user liked, inserted as an example into the next prompts (max kMaxFewShot).
struct FewShotExample {
    std::string id;
    std::string added_at;
    std::optional<std::string> project;
    std::string note;
    nlohmann::json output;
};
TC_DEFINE_JSON(FewShotExample, id, added_at, project, note, output)

struct FewShotSet {
    int schema_version{1};
    std::string prompt;
    std::vector<FewShotExample> examples;
};
TC_DEFINE_JSON(FewShotSet, schema_version, prompt, examples)

inline constexpr std::size_t kMaxFewShot = 3;

// ---------------------------------------------------------------- data/eval_history.json

// One `travelcut eval` run of a prompt on the golden set (written from Fase 15).
struct EvalRun {
    std::string id;
    std::string ran_at;
    std::string prompt;
    int prompt_version{1};
    std::string provider;
    std::string model;
    double score{0.0};  // 0..100
    std::map<std::string, double> rules;
};
TC_DEFINE_JSON(EvalRun, id, ran_at, prompt, prompt_version, provider, model, score, rules)

struct EvalHistory {
    int schema_version{1};
    std::vector<EvalRun> runs;
};
TC_DEFINE_JSON(EvalHistory, schema_version, runs)

// ---------------------------------------------------------------- <DATA>/data/shot_history.json

struct ShotHistoryEntry {
    std::string project;
    Theme theme{Theme::Other};
    std::vector<std::string> subtypes;
    std::string recorded_at;
    std::map<std::string, double> used_s;  // shot category -> seconds in the final edit
    int required_total{0};
    int required_fulfilled{0};
};
TC_DEFINE_JSON(ShotHistoryEntry, project, theme, subtypes, recorded_at, used_s, required_total, required_fulfilled)

struct ShotHistory {
    int schema_version{1};
    std::vector<ShotHistoryEntry> videos;
};
TC_DEFINE_JSON(ShotHistory, schema_version, videos)

// ---------------------------------------------------------------- <DATA>/data/reviews.json

// The family's answer to "is this still fun?" in the 3-monthly review.
enum class FunAnswer { Yes, Somewhat, No };
NLOHMANN_JSON_SERIALIZE_ENUM(FunAnswer,
                             {{FunAnswer::Yes, "ya"}, {FunAnswer::Somewhat, "lumayan"}, {FunAnswer::No, "tidak"}})

// Numbers of the period, computed by the program when the review is saved.
struct ReviewStats {
    int published{0};          // long videos that went live in the period
    int slots_total{0};        // upload slots of the rhythm in the period
    int slots_met{0};          // ... with a video uploaded around that day
    double manual_hours{0.0};  // manual work recorded in the period
    std::optional<double> avg_hours_per_video;
    int trips_full{0};
    int trips_casual{0};
};
TC_DEFINE_JSON(ReviewStats, published, slots_total, slots_met, manual_hours, avg_hours_per_video, trips_full,
               trips_casual)

struct Review {
    std::string id;
    std::string created_at;
    std::string period_start;  // YYYY-MM-DD
    std::string period_end;
    FunAnswer still_fun{FunAnswer::Yes};
    std::string keep;    // what the family wants to keep doing
    std::string change;  // what should change
    std::string notes;
    ReviewStats stats;
};
TC_DEFINE_JSON(Review, id, created_at, period_start, period_end, still_fun, keep, change, notes, stats)

struct ReviewList {
    int schema_version{1};
    std::vector<Review> reviews;
};
TC_DEFINE_JSON(ReviewList, schema_version, reviews)

// ---------------------------------------------------------------- document traits

// kind: schema name (schemas/<kind>.schema.json); version: current schema_version;
// file_name: name inside work/<project>/ (edit plans are named per format, see edit_plan_file()).
template <class T>
struct DocumentTraits;

#define TC_DOCUMENT(Type, kind_name, file, current_version) \
    template <>                                             \
    struct DocumentTraits<Type> {                           \
        static constexpr std::string_view kind = kind_name; \
        static constexpr std::string_view file_name = file; \
        static constexpr int version = current_version;     \
    };

TC_DOCUMENT(Project, "project", "project.json", 1)
TC_DOCUMENT(Brief, "brief", "brief.json", 1)
TC_DOCUMENT(ShotList, "shotlist", "shotlist.json", 1)
TC_DOCUMENT(ClipList, "clips", "clips.json", 1)
TC_DOCUMENT(Transcript, "transcript", "transcript.json", 1)
TC_DOCUMENT(SceneList, "scenes", "scenes.json", 1)
TC_DOCUMENT(GapReport, "gap_report", "gap_report.json", 1)
TC_DOCUMENT(EditPlan, "edit_plan", "edit_plan.json", 1)
TC_DOCUMENT(ClipSummaryList, "clip_summaries", "clip_summaries.json", 1)
TC_DOCUMENT(MusicPlan, "music", "music.json", 1)
TC_DOCUMENT(MusicLibrary, "music_library", "music_library.json", 2)
TC_DOCUMENT(MusicHistory, "music_history", "music_history.json", 1)
TC_DOCUMENT(SongSearchList, "song_search", "saran_lagu.json", 1)
TC_DOCUMENT(RenderInfo, "render", "render.json", 1)
TC_DOCUMENT(ThumbnailSet, "thumbnails", "thumbnails.json", 1)
TC_DOCUMENT(YoutubeMetadata, "youtube", "youtube.json", 1)
TC_DOCUMENT(QualityReport, "quality_report", "quality_report.json", 1)
TC_DOCUMENT(BackupStatus, "backup", "backup.json", 1)
TC_DOCUMENT(WorkLog, "worklog", "worklog.json", 1)
TC_DOCUMENT(Costs, "costs", "costs.json", 1)
TC_DOCUMENT(KidsRating, "kids_rating", "kids_rating.json", 1)
TC_DOCUMENT(JobList, "jobs", "jobs.json", 1)
TC_DOCUMENT(FeedbackList, "feedback", "feedback.json", 1)
TC_DOCUMENT(FewShotSet, "fewshot", "fewshot.json", 1)
TC_DOCUMENT(EvalHistory, "eval_history", "eval_history.json", 1)
TC_DOCUMENT(ShotHistory, "shot_history", "shot_history.json", 1)
TC_DOCUMENT(LocationLibrary, "locations", "locations.json", 1)
TC_DOCUMENT(ReviewList, "reviews", "reviews.json", 1)
TC_DOCUMENT(NarrationList, "narration", "narration.json", 1)
TC_DOCUMENT(ColorMatch, "color_match", "color_match.json", 1)

#undef TC_DOCUMENT

// "edit_plan.panduan_keluarga.json", or "edit_plan.panduan_keluarga.ai.json" for the AI snapshot.
std::string edit_plan_file(std::string_view format, bool ai_snapshot = false);
// "render.<format>.json" or "render.<format>.preview.json"
std::string render_info_file(std::string_view format, bool preview);
// Files kept once per video output: the main output uses `file_name` as is ("music.json"),
// other outputs insert their id ("music.shorts-1.json").
std::string output_file_name(std::string_view file_name, std::string_view output, std::string_view main_output);

}  // namespace tc::models
