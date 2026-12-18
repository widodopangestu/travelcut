#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "core/Error.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// Device key used for per-camera clock offsets, e.g. "Apple iPhone 13" or "Kamera tanpa nama (.MTS)".
std::string device_name(const std::optional<std::string>& make, const std::optional<std::string>& model,
                        std::string_view extension);

// Stable clip id from the source path, so re-running ingest (or changing an offset) keeps
// transcripts and plans pointing at the same clip.
std::string clip_id_for(std::string_view source_path);

// Applies per-device clock offsets (seconds added to the camera time) to recorded_at, writes
// recorded_at_corrected and sorts clips chronologically. Clips without a time keep their
// relative order after all timed clips; ties are broken by file name.
void apply_clock_offsets(models::ClipList& clips, const std::map<std::string, double>& offsets_s);

// Offset for `device_b` so that moment `t_b` (seconds into clip b) lines up with moment `t_a`
// (seconds into clip a) of another camera. Uses a's current corrected time.
Result<double> offset_from_matching_moment(const models::ClipList& clips, std::string_view clip_a, double t_a,
                                           std::string_view clip_b, double t_b,
                                           const std::map<std::string, double>& offsets_s);

// Parses "+3600", "-90.5" (seconds) or "+1:00:00", "-0:05" ([+-]H:MM[:SS]).
std::optional<double> parse_clock_offset(std::string_view text);

// "+1:00:00" style text for an offset in seconds.
std::string format_clock_offset(double seconds);

// Stores the offset for `device` in project.json and re-sorts clips.json (if ingest ran).
// An offset of 0 removes the entry.
Result<models::ClipList> set_camera_offset(const Paths& paths, const std::string& project, const std::string& device,
                                           double seconds);

}  // namespace tc
