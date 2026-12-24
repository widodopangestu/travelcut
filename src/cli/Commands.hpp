#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/Config.hpp"
#include "core/Paths.hpp"

namespace tc::cli {

struct NewArgs {
    std::string project;
    std::vector<std::string> inputs;
    std::string name;
    std::string format{"panduan_keluarga"};
    std::string theme{"lainnya"};
    bool casual{false};
    std::vector<std::string> extra_formats;  // --tambahan, e.g. shorts
};

struct RunArgs {
    std::string project;
    std::string from;
    std::string to;
};

struct ClockArgs {
    std::string project;
    std::vector<std::string> set;    // "<perangkat>=<selisih>"
    std::vector<std::string> match;  // two items "<klip>@<detik>"
};

struct RenderArgs {
    std::string project;
    bool preview{false};
    std::string format;     // empty: the project's format
    bool subtitles{false};  // burn subtitles into the video
};

struct CheckArgs {
    std::string project;
    bool preview{false};
    std::string format;
    bool json{false};
};

struct BackupArgs {
    std::string project;
    std::string to;      // empty: show the status
    bool verify{false};  // --verifikasi: hash every recorded copy again
};

struct WorklogArgs {
    std::string project;
    std::string step;  // empty: show the summary
    double minutes{0.0};
    std::string note;
    std::string date;  // YYYY-MM-DD, default today
};

struct ScheduleArgs {
    std::string project;
    std::string trip_start;  // --trip-mulai
    std::string trip_end;    // --trip-selesai
    std::string upload;      // --tayang (YYYY-MM-DD, or "kosong" to clear)
    std::string trip_type;   // --tipe syuting_penuh | santai
};

struct CalendarArgs {
    std::string month;  // --bulan YYYY-MM
    bool json{false};
};

struct ReviewArgs {
    std::string fun;  // --seru ya | lumayan | tidak; empty: show the period and past reviews
    std::string keep;
    std::string change;
    std::string notes;
};

// travelcut answer <proyek> [<tugas> [<file>]] [--prompt | --lewati | --tanya-lagi]
struct AnswerArgs {
    std::string project;
    std::string task;
    std::string file;  // Claude's answer as pasted ("-" = standard input)
    bool show_prompt{false};
    bool skip{false};
    bool reopen{false};
};

struct CleanArgs {
    std::string project;
    bool yes{false};    // --ya: no question
    bool force{false};  // --paksa: also for projects that are not published yet
};

struct ArchiveArgs {
    std::string project;
    bool yes{false};
    bool force{false};
    bool restore{false};  // --pulihkan
};

struct PlanEditArgs {
    std::string project;
    std::string format;      // --format: output id, e.g. shorts-2 (empty: the main format)
    bool check_only{false};  // --cek: validate without opening the editor
};

struct ShotListArgs {
    std::string project;
    std::string brief_file;  // --brief: YAML or JSON brief to save first
    bool no_ai{false};       // --tanpa-ai
    bool show{false};        // --tampil: only print the saved list
    bool again{false};       // --ulang: make it again even if the brief did not change
    bool example{false};     // --contoh-brief
};

struct GapsArgs {
    std::string project;
    bool no_ai{false};
    bool json{false};
};

// The brief example printed by `shotlist --contoh-brief` (fictional data).
std::string_view example_brief_yaml();

// Each returns the process exit code (0 ok, 1 problem).
int cmd_new(const Paths& paths, const NewArgs& args);
int cmd_run(const Paths& paths, const Config& config, const RunArgs& args, bool verbose);
int cmd_clock(const Paths& paths, const ClockArgs& args);
int cmd_render(const Paths& paths, const Config& config, const RenderArgs& args, bool verbose);
// Shows or changes the project status (rencana ... tayang); terjadwal takes --tanggal.
int cmd_status(const Paths& paths, const std::string& project, const std::string& status, const std::string& date);
int cmd_schedule(const Paths& paths, const ScheduleArgs& args);
int cmd_calendar(const Paths& paths, const Config& config, const CalendarArgs& args);
int cmd_review(const Paths& paths, const Config& config, const ReviewArgs& args);
int cmd_answer(const Paths& paths, const AnswerArgs& args);
int cmd_backup(const Paths& paths, const BackupArgs& args);
int cmd_check(const Paths& paths, const Config& config, const CheckArgs& args, bool verbose);
int cmd_shotlist(const Paths& paths, const Config& config, const ShotListArgs& args, bool verbose);
int cmd_gaps(const Paths& paths, const Config& config, const GapsArgs& args, bool verbose);
int cmd_worklog(const Paths& paths, const WorklogArgs& args);
int cmd_clean(const Paths& paths, const CleanArgs& args);
int cmd_archive(const Paths& paths, const ArchiveArgs& args);

// Regenerable folders inside work/<project>/ removed by clean and archive.
const std::vector<std::string>& temporary_folders();

int cmd_plan_edit(const Paths& paths, const PlanEditArgs& args);

// The editor for plan-edit: $VISUAL, then $EDITOR (split on spaces, e.g. "code --wait"), else
// notepad on Windows and nano elsewhere.
std::vector<std::string> editor_command(const char* visual, const char* editor);

// Names of the pipeline stages available in this version, in order.
std::vector<std::string> pipeline_stage_names();

// travelcut music <aksi> ... (Bank Musik, Fase 11)
struct MusicArgs {
    std::string action;  // import, list, edit, license, label, report
    std::string track;
    bool no_ai{false};
    bool json{false};
    // edit
    std::optional<std::string> title;
    std::optional<std::string> artist;
    std::optional<std::string> moods;        // "pantai_ceria,hangat_keluarga"
    std::optional<std::string> story_parts;  // "pembuka,puncak"
    std::optional<std::string> vocal;        // ya | tidak | otomatis
    // license
    std::optional<std::string> source;
    std::optional<std::string> source_name;
    std::optional<std::string> license;
    std::optional<std::string> url;
    std::optional<std::string> proof;  // file to copy next to the song
    std::optional<std::string> credit;
};

int cmd_music(const Paths& paths, const Config& config, const MusicArgs& args, bool verbose);

struct NarrationArgs {
    std::string action;  // import, list, place, unplace, filter, delete
    std::string project;
    std::string take;
    std::string file;
    std::string slot{"lainnya"};
    std::string label;
    std::string filter{"afftdn"};
    std::string format;
    std::optional<std::string> section;
    std::optional<std::size_t> position;  // 1-based, as shown to the user
    std::optional<std::string> clip;
    std::optional<double> start_s;
};

int cmd_narration(const Paths& paths, const Config& config, const NarrationArgs& args);

struct ColorArgs {
    std::string project;
    std::optional<std::string> reference;
    bool off{false};
    bool on{false};
    bool remeasure{false};
    bool json{false};
};

int cmd_color(const Paths& paths, const ColorArgs& args);

struct BrandArgs {
    std::string action;  // "" (status) or font
    std::string font_file;
    std::string license_file;
    bool json{false};
};

int cmd_brand(const Paths& paths, const BrandArgs& args);

}  // namespace tc::cli
