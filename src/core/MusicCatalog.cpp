#include "core/MusicCatalog.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <ranges>
#include <set>

#include "core/Document.hpp"
#include "core/FileLock.hpp"
#include "core/MusicPicker.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::string_view kLibraryLock = "music_library.lock";
constexpr double kLively = 0.6;
constexpr double kCalm = 0.35;
constexpr double kFastBpm = 115.0;
constexpr double kSlowBpm = 90.0;
constexpr double kVocalLikely = 0.3;
constexpr double kBuildUp = 0.45;
constexpr std::size_t kMaxIdLength = 60;

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool contains(std::string_view haystack, std::string_view needle) {
    return haystack.find(needle) != std::string_view::npos;
}

bool has_mood(const MusicConfig& config, std::string_view id) {
    return std::ranges::any_of(config.moods, [&](const MusicMood& m) { return m.id == id; });
}

}  // namespace

std::string source_label(models::MusicSource source) {
    switch (source) {
    case models::MusicSource::YoutubeAudioLibrary:
        return "YouTube Audio Library";
    case models::MusicSource::Ncs:
        return "NCS";
    case models::MusicSource::Pixabay:
        return "Pixabay";
    case models::MusicSource::Fma:
        return "Free Music Archive";
    case models::MusicSource::Incompetech:
        return "Incompetech";
    case models::MusicSource::Other:
        return "Lainnya";
    case models::MusicSource::None:
        break;
    }
    return "";
}

std::string source_label(const models::MusicTrack& track) {
    if (track.source == models::MusicSource::Other && !track.source_name.empty()) {
        return track.source_name;
    }
    return source_label(track.source);
}

std::pair<models::MusicSource, std::string> source_from_text(std::string_view text) {
    const auto t = lower(text);
    if (t.empty()) {
        return {models::MusicSource::None, ""};
    }
    if (contains(t, "youtube")) {
        return {models::MusicSource::YoutubeAudioLibrary, ""};
    }
    if (t == "ncs" || contains(t, "nocopyrightsounds") || contains(t, "no copyright sounds")) {
        return {models::MusicSource::Ncs, ""};
    }
    if (contains(t, "pixabay")) {
        return {models::MusicSource::Pixabay, ""};
    }
    if (t == "fma" || contains(t, "free music archive")) {
        return {models::MusicSource::Fma, ""};
    }
    if (contains(t, "incompetech")) {
        return {models::MusicSource::Incompetech, ""};
    }
    return {models::MusicSource::Other, std::string(text)};
}

Result<void> migrate_music_library_v1(nlohmann::json& document) {
    if (!document.contains("tracks") || !document["tracks"].is_array()) {
        return {};
    }
    for (auto& track : document["tracks"]) {
        if (!track.is_object() || !track.contains("source") || !track["source"].is_string()) {
            continue;
        }
        const auto [source, name] = source_from_text(track["source"].get<std::string>());
        track["source"] = source;
        if (!name.empty()) {
            track["source_name"] = name;
        }
    }
    return {};
}

std::vector<std::string> license_warnings(std::string_view license) {
    // Split into words: "CC BY-NC-SA 4.0" -> CC, BY, NC, SA, 4, 0.
    std::set<std::string> words;
    std::string word;
    const auto upper = [](unsigned char c) { return static_cast<char>(std::toupper(c)); };
    for (const char c : license) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            word += upper(static_cast<unsigned char>(c));
        } else if (!word.empty()) {
            words.insert(std::exchange(word, {}));
        }
    }
    if (!word.empty()) {
        words.insert(word);
    }
    const auto t = lower(license);
    std::vector<std::string> out;
    if (words.contains("NC") || contains(t, "noncommercial") || contains(t, "non-commercial") ||
        contains(t, "non commercial")) {
        out.emplace_back(
            "Lisensi NC (NonCommercial): lagu tidak boleh dipakai di video yang menghasilkan uang (monetisasi, "
            "sponsor). Pilih lagu lain jika channel dimonetisasi.");
    }
    if (words.contains("ND") || contains(t, "noderiv") || contains(t, "no derivatives") ||
        contains(t, "no-derivatives")) {
        out.emplace_back(
            "Lisensi ND (NoDerivatives): lagu tidak boleh diubah. Memotong, mengulang, atau mengecilkan volume "
            "di bawah suara bisa dianggap mengubah; sebaiknya pilih lagu lain.");
    }
    return out;
}

fs::path music_file_path(const Paths& paths, const std::string& relative) {
    const fs::path file(relative);
    return file.is_absolute() ? file : paths.music_library_dir() / file;
}

LicenseCheck check_license(const Paths& paths, const models::MusicTrack& track) {
    std::error_code ec;
    return check_license_fields(
        track, !track.proof_file.empty() && fs::is_regular_file(music_file_path(paths, track.proof_file), ec));
}

LicenseCheck check_license_fields(const models::MusicTrack& track, bool proof_exists) {
    LicenseCheck out;
    if (track.source == models::MusicSource::None ||
        (track.source == models::MusicSource::Other && track.source_name.empty())) {
        out.missing.emplace_back("sumber");
    }
    if (track.license.empty()) {
        out.missing.emplace_back("jenis lisensi");
    }
    if (!track.source_url.starts_with("https://") && !track.source_url.starts_with("http://")) {
        out.missing.emplace_back("URL halaman sumber");
    }
    if (!proof_exists) {
        out.missing.emplace_back("file bukti");
    }
    if (track.credit.empty()) {
        out.missing.emplace_back("teks kredit");
    }
    out.warnings = license_warnings(track.license);
    return out;
}

bool track_usable(const Paths& paths, const models::MusicTrack& track) {
    std::error_code ec;
    return check_license(paths, track).complete() && fs::is_regular_file(music_file_path(paths, track.file), ec);
}

Result<models::MusicLibrary> load_music_library(const Paths& paths) {
    if (!fs::exists(paths.music_library_file())) {
        return models::MusicLibrary{};
    }
    auto loaded = load_document<models::MusicLibrary>(paths.music_library_file());
    if (!loaded) {
        return make_error(loaded.error().code,
                          "music/music_library.json tidak valid: " + loaded.error().message +
                              " Pulihkan dari file .bak di folder music/ atau perbaiki isinya.",
                          loaded.error().detail);
    }
    return loaded;
}

Result<models::MusicLibrary> change_music_library(const Paths& paths,
                                                  const std::function<Result<void>(models::MusicLibrary&)>& change,
                                                  const std::stop_token& stop) {
    std::error_code ec;
    fs::create_directories(paths.music_dir(), ec);
    auto lock = FileLock::lock(paths.music_dir() / kLibraryLock, stop, [] {});
    if (!lock) {
        return tl::unexpected(lock.error());
    }
    auto library = load_music_library(paths);
    if (!library) {
        return tl::unexpected(library.error());
    }
    if (auto changed = change(*library); !changed) {
        return tl::unexpected(changed.error());
    }
    if (auto saved = save_document(paths.music_library_file(), *library); !saved) {
        return tl::unexpected(saved.error());
    }
    return library;
}

std::string make_track_id(const models::MusicLibrary& library, std::string_view title) {
    std::string base;
    bool dash = false;
    for (const char c : title) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) != 0 && u < 0x80) {  // NOLINT(readability-magic-numbers): ASCII only
            base += static_cast<char>(std::tolower(u));
            dash = false;
        } else if (!base.empty() && !dash) {
            base += '-';
            dash = true;
        }
    }
    while (!base.empty() && base.back() == '-') {
        base.pop_back();
    }
    if (base.size() > kMaxIdLength) {
        base.resize(kMaxIdLength);
    }
    if (base.empty()) {
        base = "lagu";
    }
    const auto taken = [&](const std::string& id) {
        return std::ranges::any_of(library.tracks, [&](const models::MusicTrack& t) { return t.id == id; });
    };
    std::string id = base;
    for (int n = 2; taken(id); ++n) {
        id = std::format("{}-{}", base, n);
    }
    return id;
}

AudioFeatures features_of(const models::MusicTrack& track) {
    AudioFeatures f;
    f.duration_s = track.duration_s;
    f.bpm = track.bpm;
    if (track.analysis) {
        f.bpm = track.analysis->bpm ? track.analysis->bpm : track.bpm;
        f.energy = track.analysis->energy;
        f.energy_variation = track.analysis->energy_variation;
        f.vocal_score = track.analysis->vocal_score;
    }
    if (track.vocal) {
        f.vocal_score = *track.vocal ? 1.0 : 0.0;
    }
    return f;
}

MusicTags rule_tags(const AudioFeatures& f, const MusicConfig& config) {
    MusicTags out;
    const double bpm = f.bpm.value_or(0.0);
    const bool fast = bpm >= kFastBpm;
    const bool slow = bpm > 0.0 && bpm < kSlowBpm;
    std::vector<std::string> wanted;
    if (f.energy >= kLively && fast) {
        wanted = {"energik", "pantai_ceria", "petualangan_hutan"};
    } else if (f.energy >= kLively && f.energy_variation >= kBuildUp) {
        wanted = {"epik", "petualangan_hutan"};
    } else if (f.energy >= kLively) {
        wanted = {"pantai_ceria", "hangat_keluarga", "petualangan_hutan"};
    } else if (f.energy < kCalm || slow) {
        wanted = {"gunung_tenang", "haru", "santai"};
    } else {
        wanted = {"tropis_santai", "hangat_keluarga", "santai"};
    }
    for (const auto& m : wanted) {
        if (has_mood(config, m)) {
            out.moods.push_back(m);
        }
    }
    if (out.moods.empty() && !config.moods.empty()) {
        out.moods.push_back(config.moods.front().id);
    }
    std::vector<std::string> parts;
    if (f.energy >= kLively) {
        parts = {"pembuka", "puncak", "aktivitas"};
    } else if (f.energy < kCalm) {
        parts = {"penutup", "perjalanan"};
    } else {
        parts = {"aktivitas", "kuliner", "perjalanan"};
    }
    for (const auto& p : parts) {
        if (std::ranges::any_of(config.story_parts, [&](const StoryPart& s) { return s.id == p; })) {
            out.story_parts.push_back(p);
        }
    }
    out.reason = std::format("Dari pengukuran: tempo {}, energi {:.2f}{}.",
                             f.bpm ? std::format("{:.0f} BPM", *f.bpm) : std::string("tidak tetap"), f.energy,
                             f.vocal_score >= kVocalLikely ? ", kemungkinan ada vokal" : "");
    return out;
}

std::string story_part_of(const MusicConfig& config, std::string_view section_id) {
    for (const auto& part : config.story_parts) {
        if (part.id == section_id || std::ranges::find(part.sections, section_id) != part.sections.end()) {
            return part.id;
        }
    }
    return "";
}

MusicStock music_stock(const Paths& paths, const models::MusicLibrary& library, const models::MusicHistory& history,
                       const MusicConfig& config) {
    MusicStock out;
    std::map<std::string, std::size_t> index;
    for (const auto& m : config.moods) {
        index[m.id] = out.moods.size();
        out.moods.push_back({m.id, m.label, 0, 0, config.min_tracks_per_mood, 0});
    }
    // The last kRecentProjects projects that used music, most recent first.
    std::vector<std::string> recent;
    for (const auto& use : std::ranges::reverse_view(history.uses)) {
        if (std::ranges::find(recent, use.project) == recent.end()) {
            recent.push_back(use.project);
        }
    }
    if (recent.size() > static_cast<std::size_t>(kRecentProjects)) {
        recent.resize(kRecentProjects);
    }
    for (const auto& track : library.tracks) {
        const bool usable = track_usable(paths, track);
        (usable ? out.usable : out.incomplete) += 1;
        bool tagged = false;
        for (const auto& mood : track.moods) {
            if (const auto it = index.find(mood); it != index.end()) {
                tagged = true;
                (usable ? out.moods[it->second].usable : out.moods[it->second].incomplete) += 1;
            }
        }
        if (!tagged) {
            out.untagged.push_back(track.id);
        }
        TrackUsage usage;
        usage.id = track.id;
        std::set<std::string> projects;
        std::set<std::string> recent_projects;
        for (const auto& use : history.uses) {
            if (use.track_id != track.id) {
                continue;
            }
            ++usage.uses;
            projects.insert(use.project);
            if (!usage.last_used || use.used_at > *usage.last_used) {
                usage.last_used = use.used_at;
            }
            if (std::ranges::find(recent, use.project) != recent.end()) {
                recent_projects.insert(use.project);
            }
        }
        usage.projects = static_cast<int>(projects.size());
        usage.overused = recent_projects.size() >= static_cast<std::size_t>(kOverusedInRecent);
        out.usage.push_back(std::move(usage));
    }
    for (auto& m : out.moods) {
        m.short_by = std::max(0, m.target - m.usable);
    }
    return out;
}

models::SongSearchList rule_search(const MusicStock& stock, const MusicConfig& config, const std::string& now) {
    models::SongSearchList out;
    out.created_at = now;
    out.made_by = models::TagOrigin::Rules;
    std::vector<const MoodStock*> short_moods;
    for (const auto& m : stock.moods) {
        if (m.short_by > 0) {
            short_moods.push_back(&m);
        }
    }
    std::ranges::stable_sort(short_moods, std::greater{}, &MoodStock::short_by);
    for (const auto* m : short_moods) {
        const auto mood = std::ranges::find(config.moods, m->mood, &MusicMood::id);
        models::SongSearch s;
        s.mood = m->mood;
        s.bpm_min = mood->bpm_min;
        s.bpm_max = mood->bpm_max;
        // "ukulele, gitar akustik; cerah" -> instruments before the semicolon.
        const auto hint = std::string_view(mood->hint);
        const auto instruments = hint.substr(0, hint.find(';'));
        for (auto part : std::views::split(instruments, ',')) {
            std::string_view w(part.begin(), part.end());
            while (!w.empty() && w.front() == ' ') {
                w.remove_prefix(1);
            }
            if (!w.empty()) {
                s.instruments.emplace_back(w);
            }
        }
        s.keywords = mood->search;
        if (s.keywords.empty()) {
            s.keywords = {mood->label + " instrumental"};
        }
        s.sources = {models::MusicSource::YoutubeAudioLibrary, models::MusicSource::Pixabay};
        s.note = std::format(
            "Kurang {} lagu (ada {}, patokan {}). Pilih yang instrumental agar tidak bertabrakan "
            "dengan suara bicara.",
            m->short_by, m->usable, m->target);
        out.items.push_back(std::move(s));
    }
    return out;
}

}  // namespace tc
