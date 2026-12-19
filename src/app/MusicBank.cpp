#include "app/MusicBank.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <set>

#include "core/Document.hpp"
#include "core/Prompt.hpp"
#include "core/Sha256.hpp"
#include "core/TimeUtil.hpp"
#include "services/FFmpeg.hpp"
#include "services/RenderArgs.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::array kSongExtensions = {".mp3", ".wav", ".m4a", ".aac", ".ogg", ".oga", ".opus", ".flac"};
constexpr std::array kProofExtensions = {".pdf", ".png", ".jpg", ".jpeg", ".webp", ".txt", ".html", ".htm"};
constexpr std::string_view kDuplicateDir = "duplikat";
constexpr std::string_view kFailedDir = "gagal";
constexpr std::size_t kMaxFileName = 120;
constexpr double kSecondsPerMinute = 60.0;
constexpr std::size_t kMaxProofBytes = 20UL * 1024UL * 1024UL;
constexpr std::size_t kMaxSongBytes = 60UL * 1024UL * 1024UL;
constexpr double kVocalLikely = 0.3;
constexpr std::size_t kMaxTextField = 300;
constexpr std::size_t kMaxCredit = 500;

std::string vocal_text(const std::optional<bool>& by_user, double score) {
    if (by_user) {
        return *by_user ? "ada (menurut pengguna)" : "tidak ada (menurut pengguna)";
    }
    return score >= kVocalLikely ? std::format("kemungkinan ada (skor {:.2f})", score)
                                 : std::format("kemungkinan tidak ada (skor {:.2f})", score);
}

// The plain text fields of a track a user may edit (title, artist, license, source_name).
std::string& field_of(models::MusicTrack& track, const std::string& key) {
    if (key == "title") {
        return track.title;
    }
    if (key == "artist") {
        return track.artist;
    }
    if (key == "license") {
        return track.license;
    }
    return track.source_name;
}

std::string lower_ext(const fs::path& file) {
    auto ext = file.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

// "Ombak Pagi.lisensi.png" and "Ombak Pagi.png" both belong to "Ombak Pagi.mp3".
std::string proof_stem(const fs::path& file) {
    auto stem = file.stem().string();
    for (const std::string_view suffix : {".lisensi", ".license", ".bukti"}) {
        if (stem.size() > suffix.size() && stem.ends_with(suffix)) {
            stem.resize(stem.size() - suffix.size());
        }
    }
    return stem;
}

bool settled(const fs::path& file, std::chrono::seconds settle) {
    std::error_code ec;
    const auto written = fs::last_write_time(file, ec);
    if (ec) {
        return false;
    }
    return fs::file_time_type::clock::now() - written >= settle;
}

// Moves within <DATA>; across disks it copies and removes.
Result<void> move_file(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    if (!ec) {
        return {};
    }
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "File " + from.filename().string() + " tidak bisa dipindah.", ec.message());
    }
    fs::remove(from, ec);
    return {};
}

fs::path unique_path(const fs::path& dir, const std::string& name) {
    fs::path candidate = dir / name;
    const auto stem = fs::path(name).stem().string();
    const auto ext = fs::path(name).extension().string();
    for (int n = 2; fs::exists(candidate); ++n) {
        candidate = dir / std::format("{} ({}){}", stem, n, ext);
    }
    return candidate;
}

std::string tag_value(const nlohmann::json& tags, std::string_view key) {
    if (!tags.is_object()) {
        return "";
    }
    for (const auto& [k, v] : tags.items()) {
        std::string lk = k;
        std::ranges::transform(lk, lk.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lk == key && v.is_string()) {
            return v.get<std::string>();
        }
    }
    return "";
}

std::string join(const std::vector<std::string>& items, std::string_view sep = ", ") {
    std::string out;
    for (const auto& i : items) {
        out += (out.empty() ? "" : std::string(sep)) + i;
    }
    return out;
}

void report(const ProgressCallback& progress, double percent, std::string message) {
    if (progress) {
        progress({"musik", percent, std::move(message)});
    }
}

// A safe file name: no folders, no control characters, not hidden.
Result<std::string> safe_name(const std::string& file_name) {
    auto name = fs::path(file_name).filename().string();
    if (name.empty() || name.starts_with('.') || name.size() > kMaxFileName ||
        std::ranges::any_of(name, [](unsigned char c) { return c < 0x20 || c == '\\' || c == ':'; })) {
        return make_error(ErrorCode::InvalidArgument,
                          "Nama file \"" + file_name +
                              "\" tidak bisa dipakai. Ganti nama filenya (tanpa garis miring "
                              "atau titik di depan) lalu coba lagi.");
    }
    return name;
}

models::MusicTrack* find_track(models::MusicLibrary& library, const std::string& id) {
    const auto it = std::ranges::find(library.tracks, id, &models::MusicTrack::id);
    return it == library.tracks.end() ? nullptr : &*it;
}

Error no_track(const std::string& id) {
    return Error{ErrorCode::NotFound, "Lagu \"" + id + "\" tidak ada di Bank Musik.", ""};
}

std::string moods_text(const MusicConfig& config) {
    std::string out;
    for (const auto& m : config.moods) {
        out += std::format("- {}: {} ({}–{} BPM; {})\n", m.id, m.label, m.bpm_min, m.bpm_max, m.hint);
    }
    return out;
}

std::string parts_text(const MusicConfig& config) {
    std::string out;
    for (const auto& p : config.story_parts) {
        out += std::format("- {}: {}\n", p.id, p.label);
    }
    return out;
}

}  // namespace

bool is_song_file(const fs::path& file) {
    return std::ranges::find(kSongExtensions, lower_ext(file)) != kSongExtensions.end();
}

bool is_proof_file(const fs::path& file) {
    return std::ranges::find(kProofExtensions, lower_ext(file)) != kProofExtensions.end();
}

std::vector<InboxFile> list_inbox(const Paths& paths, std::chrono::seconds settle) {
    std::vector<InboxFile> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(paths.music_dir() / "inbox", ec)) {
        if (!entry.is_regular_file(ec) || entry.path().filename().string().starts_with('.')) {
            continue;
        }
        InboxFile f;
        f.name = entry.path().filename().string();
        f.size = entry.file_size(ec);
        f.settling = !settled(entry.path(), settle);
        f.song = is_song_file(entry.path());
        out.push_back(std::move(f));
    }
    std::ranges::sort(out, {}, &InboxFile::name);
    return out;
}

int inbox_ready(const Paths& paths, std::chrono::seconds settle) {
    const auto files = list_inbox(paths, settle);
    return static_cast<int>(std::ranges::count_if(files, [](const InboxFile& f) { return f.song && !f.settling; }));
}

Result<SongFacts> analyze_song(IProcessRunner& process, const ToolsConfig& tools, const fs::path& file,
                               const std::stop_token& stop) {
    ProcessOptions options;
    options.stop = stop;
    auto probed = process.run(ffprobe_args(tools, file), options);
    if (!probed) {
        if (probed.error().code == ErrorCode::NotFound) {
            return make_error(ErrorCode::NotFound,
                              "ffprobe tidak ditemukan. Pasang FFmpeg lalu jalankan travelcut doctor.");
        }
        return tl::unexpected(probed.error());
    }
    if (probed->exit_code != 0) {
        return make_error(ErrorCode::Process,
                          "File ini tidak bisa dibaca sebagai audio; mungkin rusak atau belum "
                          "selesai diunduh.");
    }
    const auto doc = nlohmann::json::parse(probed->out, nullptr, false);
    if (!doc.is_object()) {
        return make_error(ErrorCode::Parse, "Metadata lagu tidak bisa dibaca (output ffprobe bukan JSON).");
    }
    bool has_audio = false;
    for (const auto& stream : doc.value("streams", nlohmann::json::array())) {
        has_audio = has_audio || (stream.is_object() && stream.value("codec_type", "") == "audio");
    }
    if (!has_audio) {
        return make_error(ErrorCode::Validation, "File ini tidak berisi audio.");
    }
    SongFacts facts;
    const auto format = doc.value("format", nlohmann::json::object());
    if (format.contains("duration") && format["duration"].is_string()) {
        try {
            facts.duration_s = std::stod(format["duration"].get<std::string>());
        } catch (const std::exception&) {
            facts.duration_s = 0.0;
        }
    }
    if (facts.duration_s > kMaxSongMinutes * kSecondsPerMinute) {
        return make_error(
            ErrorCode::Validation,
            std::format("Lagu lebih dari {:.0f} menit; Bank Musik hanya untuk lagu latar.", kMaxSongMinutes));
    }
    if (format.contains("tags")) {
        facts.title = tag_value(format["tags"], "title");
        facts.artist = tag_value(format["tags"], "artist");
    }

    FFmpegRunner ffmpeg(process, tools);
    AudioAnalyzer analyzer;
    std::string carry;
    auto streamed = ffmpeg.stream(
        analysis_audio_args(tools, file), facts.duration_s,
        [&](std::string_view data) {
            carry.append(data);
            const auto count = carry.size() / sizeof(float);
            std::vector<float> samples(count);
            std::memcpy(samples.data(), carry.data(), count * sizeof(float));
            carry.erase(0, count * sizeof(float));
            analyzer.feed(samples);
        },
        stop, "lagu dianalisis");
    if (!streamed) {
        return tl::unexpected(streamed.error());
    }
    facts.features = analyzer.finish();
    if (facts.duration_s <= 0.0) {
        facts.duration_s = facts.features.duration_s;
    }
    if (auto measured = ffmpeg.run_capture(loudnorm_measure_args(tools, file), facts.duration_s, {}, stop,
                                           "loudness lagu diukur")) {
        if (auto loud = parse_loudnorm(*measured)) {
            facts.loudness_lufs = std::round(loud->input_i * 10.0) / 10.0;
            facts.true_peak_db = std::round(loud->input_tp * 10.0) / 10.0;
        }
    } else if (measured.error().code == ErrorCode::Cancelled) {
        return tl::unexpected(measured.error());
    }
    return facts;
}

std::string ImportReport::summary() const {
    std::vector<std::string> parts;
    if (!added.empty()) {
        parts.push_back(std::format("{} lagu baru masuk Bank Musik", added.size()));
    }
    if (!duplicates.empty()) {
        parts.push_back(std::format("{} sudah ada (dipindah ke inbox/duplikat)", duplicates.size()));
    }
    if (!failed.empty()) {
        parts.push_back(std::format("{} gagal (dipindah ke inbox/gagal)", failed.size()));
    }
    if (!waiting.empty()) {
        parts.push_back(std::format("{} masih disalin, diproses nanti", waiting.size()));
    }
    if (parts.empty()) {
        return "Tidak ada lagu baru di music/inbox/.";
    }
    return join(parts) + ".";
}

TagResult tag_song(const models::MusicTrack& track, const Config& config, const LlmProviderFactory& llm,
                   const std::stop_token& stop) {
    TagResult out;
    const auto features = features_of(track);
    out.tags = rule_tags(features, config.music);
    if (!llm) {
        out.problem = "AI tidak dipakai";
        return out;
    }
    auto provider = llm(kMusicTaggingTask);
    if (!provider) {
        out.problem = provider.error().message;
        return out;
    }
    const double vocal = features.vocal_score;
    std::map<std::string, std::string> values = {
        {"title", track.title.empty() ? std::string("(tanpa judul)") : track.title},
        {"artist", track.artist.empty() ? std::string("artis tidak tercatat") : track.artist},
        {"file", fs::path(track.file).filename().string()},
        {"duration", std::format("{:.0f} detik", track.duration_s)},
        {"bpm",
         features.bpm ? std::format("{:.0f} BPM", *features.bpm) : std::string("tidak tetap / tidak terdeteksi")},
        {"energy", std::format("{:.2f}", features.energy)},
        {"variation", std::format("{:.2f}", features.energy_variation)},
        {"loudness", track.analysis && track.analysis->loudness_lufs
                         ? std::format("{:.1f} LUFS", *track.analysis->loudness_lufs)
                         : std::string("tidak diukur")},
        {"vocal", vocal_text(track.vocal, vocal)},
        {"moods", moods_text(config.music)},
        {"story_parts", parts_text(config.music)},
        {"feedback", ""}};
    for (int attempt = 0; attempt < kMaxLlmAttempts; ++attempt) {
        auto request = build_llm_request(kMusicTaggingTask, "music_tagging", values);
        if (!request) {
            out.problem = request.error().message;
            return out;
        }
        auto answer = request_json(**provider, *request, stop, 1);
        if (!answer) {
            if (answer.error().code == ErrorCode::Cancelled || answer.error().code == ErrorCode::Network ||
                attempt + 1 == kMaxLlmAttempts) {
                out.problem = answer.error().message;
                return out;
            }
            values["feedback"] = "\nJawaban sebelumnya tidak sesuai schema: " + answer.error().message;
            continue;
        }
        auto moods = answer->value.at("moods").get<std::vector<std::string>>();
        auto parts = answer->value.at("story_parts").get<std::vector<std::string>>();
        std::vector<std::string> wrong;
        for (const auto& m : moods) {
            if (std::ranges::find(config.music.moods, m, &MusicMood::id) == config.music.moods.end()) {
                wrong.push_back(m);
            }
        }
        for (const auto& p : parts) {
            if (std::ranges::find(config.music.story_parts, p, &StoryPart::id) == config.music.story_parts.end()) {
                wrong.push_back(p);
            }
        }
        if (wrong.empty()) {
            std::vector<std::string> unique_moods;
            for (const auto& m : moods) {
                if (std::ranges::find(unique_moods, m) == unique_moods.end()) {
                    unique_moods.push_back(m);
                }
            }
            out.tags = {std::move(unique_moods), std::move(parts), answer->value.at("reason").get<std::string>()};
            out.generated_by = answer->generated_by;
            out.problem.clear();
            return out;
        }
        out.problem = "AI memilih label di luar daftar: " + join(wrong);
        values["feedback"] = "\nJawaban sebelumnya memakai id yang tidak ada di daftar: " + join(wrong) +
                             ". Pakai hanya id dari daftar mood dan daftar bagian cerita.";
    }
    return out;
}

namespace {

void apply_tags(models::MusicTrack& track, const TagResult& tagged) {
    track.moods = tagged.tags.moods;
    track.story_parts = tagged.tags.story_parts;
    track.mood_reason = tagged.tags.reason;
    track.moods_by = tagged.generated_by ? models::TagOrigin::Ai : models::TagOrigin::Rules;
    track.tagged_by = tagged.generated_by;
}

struct Candidate {
    fs::path file;
    bool in_inbox{true};
    std::optional<fs::path> proof;
};

}  // namespace

Result<ImportReport> import_music(const Paths& paths, const Config& config, MusicBankDeps& deps,
                                  const ProgressCallback& progress, const std::stop_token& stop,
                                  std::chrono::seconds settle) {
    ImportReport out;
    const auto inbox = paths.music_dir() / "inbox";
    std::error_code ec;
    fs::create_directories(inbox, ec);
    fs::create_directories(paths.music_library_dir(), ec);
    auto current = load_music_library(paths);
    if (!current) {
        return tl::unexpected(current.error());
    }

    // Proof files by the song name they belong to.
    std::map<std::string, fs::path> proofs;
    std::vector<Candidate> todo;
    for (const auto& entry : fs::directory_iterator(inbox, ec)) {
        const auto& file = entry.path();
        if (!entry.is_regular_file(ec) || file.filename().string().starts_with('.')) {
            continue;
        }
        if (is_song_file(file)) {
            if (settled(file, settle)) {
                todo.push_back({file, true, std::nullopt});
            } else {
                out.waiting.push_back(file.filename().string());
            }
        } else if (is_proof_file(file)) {
            proofs[proof_stem(file)] = file;
        }
    }
    // Songs placed straight into music/library/ that the library does not list.
    std::set<std::string> known;
    for (const auto& t : current->tracks) {
        known.insert(t.file);
        known.insert(t.proof_file);
    }
    for (const auto& entry : fs::directory_iterator(paths.music_library_dir(), ec)) {
        const auto name = entry.path().filename().string();
        if (entry.is_regular_file(ec) && is_song_file(entry.path()) && !known.contains(name) &&
            !name.starts_with('.') && settled(entry.path(), settle)) {
            todo.push_back({entry.path(), false, std::nullopt});
        }
    }
    std::ranges::sort(todo, {}, &Candidate::file);
    for (auto& c : todo) {
        if (const auto it = proofs.find(c.file.stem().string()); it != proofs.end() && c.in_inbox) {
            c.proof = it->second;
        }
    }

    for (std::size_t i = 0; i < todo.size(); ++i) {
        if (stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Impor lagu dihentikan; lagu yang sudah selesai tetap tersimpan.");
        }
        const auto& c = todo[i];
        const auto name = c.file.filename().string();
        const double base = 100.0 * static_cast<double>(i) / static_cast<double>(todo.size());
        report(progress, base, std::format("Menganalisis {} ({} dari {})", name, i + 1, todo.size()));
        const auto fail = [&](const std::string& reason) {
            out.failed.push_back({name, reason});
            if (c.in_inbox) {
                (void)move_file(c.file, unique_path(inbox / kFailedDir, name));
            }
        };
        auto hash = sha256_file(c.file);
        if (!hash) {
            fail(hash.error().message);
            continue;
        }
        auto library = load_music_library(paths);
        if (!library) {
            return tl::unexpected(library.error());
        }
        if (std::ranges::any_of(library->tracks, [&](const models::MusicTrack& t) { return t.sha256 == *hash; })) {
            out.duplicates.push_back(name);
            if (c.in_inbox) {
                (void)move_file(c.file, unique_path(inbox / kDuplicateDir, name));
            }
            continue;
        }
        auto facts = analyze_song(deps.process, config.tools, c.file, stop);
        if (!facts) {
            if (facts.error().code == ErrorCode::Cancelled || facts.error().code == ErrorCode::NotFound) {
                return tl::unexpected(facts.error());
            }
            fail(facts.error().message);
            continue;
        }
        models::MusicTrack track;
        track.title = facts->title.empty() ? c.file.stem().string() : facts->title;
        track.artist = facts->artist;
        track.id = make_track_id(*library, track.title);
        track.duration_s = std::round(facts->duration_s * 100.0) / 100.0;
        const auto& f = facts->features;
        track.bpm = f.bpm;
        const auto r3 = [](double v) { return std::round(v * 1000.0) / 1000.0; };
        track.analysis = models::MusicAnalysis{f.bpm,
                                               r3(f.bpm_confidence),
                                               r3(f.energy),
                                               r3(f.energy_variation),
                                               facts->loudness_lufs,
                                               facts->true_peak_db,
                                               r3(f.vocal_score),
                                               r3(f.start_s),
                                               r3(f.end_s),
                                               f.waveform};
        track.sha256 = *hash;
        track.added_at = now_iso8601_utc();
        if (c.in_inbox) {
            const auto target = paths.music_library_dir() / (track.id + lower_ext(c.file));
            if (auto moved = move_file(c.file, target); !moved) {
                fail(moved.error().message);
                continue;
            }
            track.file = target.filename().string();
            if (c.proof) {
                const auto proof = paths.music_library_dir() / (track.id + ".lisensi" + lower_ext(*c.proof));
                if (move_file(*c.proof, proof)) {
                    track.proof_file = proof.filename().string();
                }
            }
        } else {
            track.file = name;
        }
        report(progress, base + 50.0 / static_cast<double>(todo.size()), std::format("Memberi label mood {}", name));
        const auto tagged = tag_song(track, config, deps.llm, stop);
        apply_tags(track, tagged);
        if (!tagged.problem.empty() && deps.llm) {
            out.ai_problems.push_back(std::format("{}: {}", track.id, tagged.problem));
        }
        auto saved = change_music_library(paths, [&](models::MusicLibrary& lib) -> Result<void> {
            track.id = make_track_id(lib, track.id);  // someone else may have taken it meanwhile
            lib.tracks.push_back(track);
            return {};
        });
        if (!saved) {
            return tl::unexpected(saved.error());
        }
        out.added.push_back(track.id);
    }
    report(progress, 100.0, out.summary());
    return out;
}

Result<models::MusicTrack> retag_track(const Paths& paths, const Config& config, const LlmProviderFactory& llm,
                                       const std::string& id, const std::stop_token& stop) {
    auto library = load_music_library(paths);
    if (!library) {
        return tl::unexpected(library.error());
    }
    const auto* track = find_track(*library, id);
    if (track == nullptr) {
        return tl::unexpected(no_track(id));
    }
    const auto tagged = tag_song(*track, config, llm, stop);
    if (!tagged.generated_by && llm) {
        return make_error(ErrorCode::Network,
                          "AI belum bisa memberi label: " + tagged.problem +
                              " Pastikan Ollama berjalan (travelcut doctor), atau isi mood sendiri.");
    }
    models::MusicTrack result;
    auto saved = change_music_library(paths, [&](models::MusicLibrary& lib) -> Result<void> {
        auto* t = find_track(lib, id);
        if (t == nullptr) {
            return tl::unexpected(no_track(id));
        }
        apply_tags(*t, tagged);
        result = *t;
        return {};
    });
    if (!saved) {
        return tl::unexpected(saved.error());
    }
    return result;
}

Result<std::optional<models::SongSearchList>> load_song_search(const Paths& paths) {
    const auto file = paths.music_dir() / models::DocumentTraits<models::SongSearchList>::file_name;
    if (!fs::exists(file)) {
        return std::optional<models::SongSearchList>{};
    }
    auto loaded = load_document<models::SongSearchList>(file);
    if (!loaded) {
        return tl::unexpected(loaded.error());
    }
    return std::optional<models::SongSearchList>(std::move(*loaded));
}

Result<models::SongSearchList> suggest_songs(const Paths& paths, const Config& config, const LlmProviderFactory& llm,
                                             const std::stop_token& stop) {
    auto library = load_music_library(paths);
    if (!library) {
        return tl::unexpected(library.error());
    }
    models::MusicHistory history;
    if (auto loaded = load_document<models::MusicHistory>(paths.music_history_file())) {
        history = std::move(*loaded);
    }
    const auto stock = music_stock(paths, *library, history, config.music);
    auto list = rule_search(stock, config.music, now_iso8601_utc());
    std::vector<std::string> short_ids;
    short_ids.reserve(list.items.size());
    for (const auto& item : list.items) {
        short_ids.push_back(item.mood);
    }
    if (llm && !short_ids.empty()) {
        if (auto provider = llm(kMusicSearchTask)) {
            std::string stock_text;
            std::string short_text;
            for (const auto& m : stock.moods) {
                stock_text += std::format("- {} ({}): {} lagu siap pakai\n", m.mood, m.label, m.usable);
                if (m.short_by > 0) {
                    const auto mood = std::ranges::find(config.music.moods, m.mood, &MusicMood::id);
                    std::string examples;
                    for (const auto& k : mood->search) {
                        examples += (examples.empty() ? "" : ", ") + std::format("\"{}\"", k);
                    }
                    short_text += std::format("- {} ({}): kurang {}; {}–{} BPM; {}; contoh kata kunci: {}\n", m.mood,
                                              m.label, m.short_by, mood->bpm_min, mood->bpm_max, mood->hint,
                                              examples.empty() ? std::string("-") : examples);
                }
            }
            std::string overused;
            for (const auto& u : stock.usage) {
                if (u.overused) {
                    const auto t = std::ranges::find(library->tracks, u.id, &models::MusicTrack::id);
                    overused += std::format("- {} ({})\n", t->title, join(t->moods));
                }
            }
            std::map<std::string, std::string> values = {{"target", std::to_string(config.music.min_tracks_per_mood)},
                                                         {"stock", stock_text},
                                                         {"short", short_text},
                                                         {"overused", overused.empty() ? "(tidak ada)" : overused},
                                                         {"feedback", ""}};
            for (int attempt = 0; attempt < kMaxLlmAttempts; ++attempt) {
                auto request = build_llm_request(kMusicSearchTask, "music_search", values);
                if (!request) {
                    return tl::unexpected(request.error());
                }
                auto answer = request_json(**provider, *request, stop, 1);
                if (!answer) {
                    if (answer.error().code == ErrorCode::Cancelled) {
                        return tl::unexpected(answer.error());
                    }
                    if (answer.error().code == ErrorCode::Network) {
                        break;
                    }
                    values["feedback"] = "\nJawaban sebelumnya tidak sesuai schema: " + answer.error().message;
                    continue;
                }
                std::vector<models::SongSearch> items;
                std::vector<std::string> wrong;
                for (const auto& s : answer->value.at("suggestions")) {
                    auto item = s.get<models::SongSearch>();
                    if (std::ranges::find(short_ids, item.mood) == short_ids.end()) {
                        wrong.push_back(item.mood);
                        continue;
                    }
                    if (item.bpm_min > item.bpm_max) {
                        std::swap(item.bpm_min, item.bpm_max);
                    }
                    if (std::ranges::none_of(items, [&](const auto& x) { return x.mood == item.mood; })) {
                        items.push_back(std::move(item));
                    }
                }
                if (!items.empty()) {
                    // Moods the AI skipped keep the rule-based suggestion.
                    for (const auto& r : list.items) {
                        if (std::ranges::none_of(items, [&](const auto& x) { return x.mood == r.mood; })) {
                            items.push_back(r);
                        }
                    }
                    list.items = std::move(items);
                    list.made_by = models::TagOrigin::Ai;
                    list.generated_by = answer->generated_by;
                    break;
                }
                values["feedback"] = "\nJawaban sebelumnya memakai mood yang tidak kurang: " + join(wrong) +
                                     ". Pakai hanya id dari daftar mood yang kurang.";
            }
        }
    }
    if (auto saved = save_document(paths.music_dir() / models::DocumentTraits<models::SongSearchList>::file_name, list);
        !saved) {
        return tl::unexpected(saved.error());
    }
    return list;
}

Result<models::MusicTrack> update_track(const Paths& paths, const Config& config, const std::string& id,
                                        const nlohmann::json& changes) {
    if (!changes.is_object() || changes.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Tidak ada perubahan yang dikirim.");
    }
    const auto text = [&](const std::string& key, std::size_t limit) -> Result<std::string> {
        const auto& v = changes.at(key);
        if (!v.is_string() || v.get<std::string>().size() > limit) {
            return make_error(ErrorCode::InvalidArgument,
                              std::format("Isian {} harus teks paling banyak {} huruf.", key, limit));
        }
        auto s = v.get<std::string>();
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
            s.pop_back();
        }
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
            s.erase(0, 1);
        }
        return s;
    };
    const auto ids = [&](const std::string& key, const auto& allowed,
                         std::string_view what) -> Result<std::vector<std::string>> {
        const auto& v = changes.at(key);
        if (!v.is_array()) {
            return make_error(ErrorCode::InvalidArgument, "Isian " + key + " harus berupa daftar.");
        }
        std::vector<std::string> out;
        for (const auto& item : v) {
            const auto s = item.is_string() ? item.get<std::string>() : std::string();
            if (std::ranges::none_of(allowed, [&](const auto& a) { return a.id == s; })) {
                return make_error(ErrorCode::InvalidArgument,
                                  std::format("{} \"{}\" tidak ada di daftar. Pilih dari daftar di Pengaturan atau "
                                              "config.yaml (bagian music).",
                                              what, s));
            }
            if (std::ranges::find(out, s) == out.end()) {
                out.push_back(s);
            }
        }
        return out;
    };
    models::MusicTrack result;
    auto saved = change_music_library(paths, [&](models::MusicLibrary& lib) -> Result<void> {
        auto* t = find_track(lib, id);
        if (t == nullptr) {
            return tl::unexpected(no_track(id));
        }
        auto track = *t;
        for (const auto& [key, value] : changes.items()) {
            if (key == "title" || key == "artist" || key == "license" || key == "source_name") {
                auto v = text(key, kMaxTextField);
                if (!v) {
                    return tl::unexpected(v.error());
                }
                field_of(track, key) = *v;
            } else if (key == "credit") {
                auto v = text(key, kMaxCredit);
                if (!v) {
                    return tl::unexpected(v.error());
                }
                track.credit = *v;
            } else if (key == "source_url") {
                auto v = text(key, kMaxCredit);
                if (!v) {
                    return tl::unexpected(v.error());
                }
                if (!v->empty() && !v->starts_with("https://") && !v->starts_with("http://")) {
                    return make_error(ErrorCode::InvalidArgument,
                                      "URL halaman sumber harus diawali https:// (salin dari address bar browser).");
                }
                track.source_url = *v;
            } else if (key == "source") {
                // Unknown text would silently become the first value: compare the round trip.
                const auto source = value.is_string() ? value.get<models::MusicSource>() : models::MusicSource::None;
                if (!value.is_string() || value.get<std::string>() != nlohmann::json(source).get<std::string>()) {
                    return make_error(ErrorCode::InvalidArgument,
                                      "Sumber lagu harus salah satu dari: youtube_audio_library, ncs, pixabay, fma, "
                                      "incompetech, lainnya.");
                }
                track.source = source;
            } else if (key == "moods") {
                auto v = ids(key, config.music.moods, "Mood");
                if (!v) {
                    return tl::unexpected(v.error());
                }
                if (v->empty()) {
                    return make_error(ErrorCode::InvalidArgument, "Pilih minimal satu mood.");
                }
                track.moods = std::move(*v);
                track.moods_by = models::TagOrigin::User;
            } else if (key == "story_parts") {
                auto v = ids(key, config.music.story_parts, "Bagian cerita");
                if (!v) {
                    return tl::unexpected(v.error());
                }
                track.story_parts = std::move(*v);
                track.moods_by = models::TagOrigin::User;
            } else if (key == "vocal") {
                if (value.is_null()) {
                    track.vocal.reset();
                } else if (value.is_boolean()) {
                    track.vocal = value.get<bool>();
                } else {
                    return make_error(ErrorCode::InvalidArgument, "Isian vocal harus true, false, atau null.");
                }
            } else {
                return make_error(ErrorCode::InvalidArgument,
                                  "Isian \"" + key +
                                      "\" tidak bisa diubah di sini. Yang bisa: title, artist, moods, story_parts, "
                                      "vocal, source, source_name, license, source_url, credit.");
            }
        }
        if (track.title.empty()) {
            return make_error(ErrorCode::InvalidArgument, "Judul lagu tidak boleh kosong.");
        }
        *t = track;
        result = track;
        return {};
    });
    if (!saved) {
        return tl::unexpected(saved.error());
    }
    return result;
}

namespace {

Result<models::MusicTrack> store_proof(const Paths& paths, const std::string& id, const std::string& file_name,
                                       const std::function<Result<void>(const fs::path&)>& write) {
    auto name = safe_name(file_name);
    if (!name) {
        return tl::unexpected(name.error());
    }
    if (!is_proof_file(*name)) {
        return make_error(
            ErrorCode::InvalidArgument,
            "File bukti harus berupa PDF, gambar (PNG, JPG, WebP), teks, atau halaman HTML yang disimpan.");
    }
    models::MusicTrack result;
    auto saved = change_music_library(paths, [&](models::MusicLibrary& lib) -> Result<void> {
        auto* t = find_track(lib, id);
        if (t == nullptr) {
            return tl::unexpected(no_track(id));
        }
        const auto target = paths.music_library_dir() / (t->id + ".lisensi" + lower_ext(*name));
        if (auto written = write(target); !written) {
            return written;
        }
        std::error_code ec;
        if (!t->proof_file.empty() && t->proof_file != target.filename().string()) {
            fs::remove(music_file_path(paths, t->proof_file), ec);  // only our own copy, inside music/library/
        }
        t->proof_file = target.filename().string();
        result = *t;
        return {};
    });
    if (!saved) {
        return tl::unexpected(saved.error());
    }
    return result;
}

Result<void> write_bytes(const fs::path& target, std::string_view bytes) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    const auto temp = fs::path(target.string() + ".tmp");
    {
        std::ofstream out(temp, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out) {
            return make_error(ErrorCode::Io, "File tidak bisa disimpan di " + target.parent_path().string() + ".");
        }
    }
    fs::rename(temp, target, ec);
    if (ec) {
        return make_error(ErrorCode::Io, "File tidak bisa disimpan.", ec.message());
    }
    return {};
}

}  // namespace

Result<models::MusicTrack> save_proof(const Paths& paths, const std::string& id, const std::string& file_name,
                                      std::string_view bytes) {
    if (bytes.empty() || bytes.size() > kMaxProofBytes) {
        return make_error(ErrorCode::InvalidArgument, "File bukti kosong atau lebih dari 20 MB.");
    }
    return store_proof(paths, id, file_name, [&](const fs::path& target) { return write_bytes(target, bytes); });
}

Result<models::MusicTrack> copy_proof(const Paths& paths, const std::string& id, const fs::path& source) {
    std::error_code ec;
    if (!fs::is_regular_file(source, ec)) {
        return make_error(ErrorCode::NotFound, "File bukti " + source.string() + " tidak ditemukan.");
    }
    if (fs::file_size(source, ec) > kMaxProofBytes) {
        return make_error(ErrorCode::InvalidArgument, "File bukti lebih dari 20 MB.");
    }
    return store_proof(paths, id, source.filename().string(), [&](const fs::path& target) -> Result<void> {
        fs::copy_file(source, target, fs::copy_options::overwrite_existing, ec);  // the original stays
        if (ec) {
            return make_error(ErrorCode::Io, "File bukti tidak bisa disalin.", ec.message());
        }
        return {};
    });
}

Result<std::string> save_to_inbox(const Paths& paths, const std::string& file_name, std::string_view bytes) {
    auto name = safe_name(file_name);
    if (!name) {
        return tl::unexpected(name.error());
    }
    if (!is_song_file(*name) && !is_proof_file(*name)) {
        return make_error(ErrorCode::InvalidArgument,
                          "Jenis file ini tidak bisa masuk Bank Musik. Lagu: MP3, WAV, M4A, AAC, OGG, Opus, FLAC; "
                          "bukti lisensi: PDF, gambar, atau teks.");
    }
    if (bytes.empty() || bytes.size() > kMaxSongBytes) {
        return make_error(ErrorCode::InvalidArgument, "File kosong atau lebih dari 60 MB.");
    }
    const auto target = unique_path(paths.music_dir() / "inbox", *name);
    if (auto written = write_bytes(target, bytes); !written) {
        return tl::unexpected(written.error());
    }
    // Written in one go (temporary file, then renamed): no need to wait until copying settles.
    std::error_code ec;
    fs::last_write_time(target, fs::file_time_type::clock::now() - kInboxSettle - std::chrono::seconds(1), ec);
    return target.filename().string();
}

}  // namespace tc
