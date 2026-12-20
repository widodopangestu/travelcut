#include "core/QualityChecker.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <ranges>
#include <set>
#include <sstream>

#include "core/MusicCatalog.hpp"
#include "core/Subtitles.hpp"
#include "core/ThumbnailPicker.hpp"
#include "core/YoutubeText.hpp"

namespace tc {

namespace {

using models::Finding;
using models::FindingLevel;

constexpr double kEps = 0.05;
constexpr double kSpeechShare = 0.2;  // segments with less speech than this are B-roll
constexpr double kFpsTolerance = 0.5;
constexpr std::size_t kMaxListed = 3;  // findings of one kind listed one by one; the rest summed up

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string seconds(double s) {
    return std::format("{:.1f}", s);
}

// "1:05" with the chapter the time falls in.
std::string at_time(double t) {
    return chapter_timestamp(t);
}

class Report {
public:
    explicit Report(const models::RenderInfo& render) : render_(render) {}

    void add(std::string rule, FindingLevel level, std::string message, std::string fix = {},
             std::optional<double> time = std::nullopt) {
        Finding f{std::move(rule), level, std::move(message), time, std::nullopt, std::move(fix)};
        if (time) {
            f.section_id = section_at(*time);
        }
        findings_.push_back(std::move(f));
    }
    void green(std::string rule, std::string message) { add(std::move(rule), FindingLevel::Green, std::move(message)); }
    void not_yet(std::string rule, std::string message) {
        add(std::move(rule), FindingLevel::NotApplicable, std::move(message));
    }

    [[nodiscard]] std::optional<std::string> section_at(double t) const {
        for (const auto& s : std::views::reverse(render_.sections)) {
            if (t + kEps >= s.start_s) {
                return s.id;
            }
        }
        return std::nullopt;
    }

    std::vector<Finding> take() { return std::move(findings_); }

private:
    const models::RenderInfo& render_;
    std::vector<Finding> findings_;
};

// Reports spans longer than the yellow threshold; red from `red_s`.
void check_spans(Report& r, const std::string& rule, const std::vector<TimeSpan>& spans, double yellow_s, double red_s,
                 const std::string& what, const std::string& fix, const std::string& ok) {
    std::size_t listed = 0;
    std::size_t rest = 0;
    for (const auto& s : spans) {
        if (s.length() + kEps < yellow_s) {
            continue;
        }
        if (listed == kMaxListed) {
            ++rest;
            continue;
        }
        ++listed;
        r.add(rule, s.length() + kEps >= red_s ? FindingLevel::Red : FindingLevel::Yellow,
              std::format("{} {} detik di {}–{}.", what, seconds(s.length()), at_time(s.start_s), at_time(s.end_s)),
              fix, s.start_s);
    }
    if (rest > 0) {
        r.add(rule, FindingLevel::Yellow, std::format("…dan {} tempat lain.", rest), fix);
    }
    if (listed == 0) {
        r.green(rule, ok);
    }
}

// ------------------------------------------------------------------ hook & rhythm

void check_logo(Report& r, const QualityInputs& in) {
    const auto& render = *in.render;
    const auto logo = std::ranges::find_if(render.overlays, [](const auto& o) { return o.kind == "logo"; });
    if (logo == render.overlays.end()) {
        if (in.brand_logo) {
            r.add("hook.logo", FindingLevel::Yellow, "Logo channel ada di folder brand, tetapi tidak ada di video ini.",
                  "Render ulang video agar logonya ikut.");
        } else {
            r.not_yet("hook.logo", "Belum ada logo channel. Simpan logo.png (atau intro animasi) di halaman Brand.");
        }
        return;
    }
    const double length = logo->to_s - logo->from_s;
    const double hook_end = render.sections.empty() ? 0.0 : render.sections.front().end_s;
    // A crossfade lets the next section start a little before the hook ends.
    const double slack = render.sections.size() > 1 ? render.sections.front().end_s - render.sections[1].start_s : 0.0;
    bool ok = true;
    if (length > in.standard.hook.logo_max_s + kEps) {
        ok = false;
        r.add("hook.logo", FindingLevel::Yellow,
              std::format("Logo channel tampil {} detik, lebih lama dari {:.0f} detik.", seconds(length),
                          in.standard.hook.logo_max_s),
              "Pendekkan intro animasi di folder brand, lalu render ulang.", logo->from_s);
    }
    if (logo->from_s + slack + kEps < hook_end) {
        ok = false;
        r.add("hook.logo", FindingLevel::Yellow,
              std::format("Logo channel muncul di {}, sebelum hook selesai.", at_time(logo->from_s)),
              "Render ulang video; logo dipasang otomatis sesudah hook.", logo->from_s);
    }
    if (ok) {
        r.green("hook.logo", std::format("Logo channel tampil {} detik sesudah hook.", seconds(length)));
    }
}

void check_hook_and_rhythm(Report& r, const QualityInputs& in) {
    const auto& render = *in.render;
    const auto& st = in.standard;
    if (render.sections.empty()) {
        r.add("hook.durasi", FindingLevel::Red, "Video tidak punya bagian cerita.", "Render ulang video.");
    } else if (render.sections.front().end_s > st.hook.max_s + kEps) {
        r.add("hook.durasi", FindingLevel::Yellow,
              std::format("Bagian pembuka berakhir di {}, lebih lama dari {:.0f} detik; penonton bisa pergi sebelum "
                          "momen terbaik.",
                          at_time(render.sections.front().end_s), st.hook.max_s),
              "Pendekkan bagian pembuka lewat travelcut plan-edit, lalu render ulang.", 0.0);
    } else {
        r.green("hook.durasi", std::format("Bagian pembuka selesai dalam {:.0f} detik.", st.hook.max_s));
    }
    check_logo(r, in);

    if (in.plan == nullptr) {
        r.not_yet("ritme.broll", "Rencana edit tidak ditemukan.");
        return;
    }
    std::map<std::string, const models::Segment*> by_id;
    for (const auto& section : in.plan->sections) {
        for (const auto& seg : section.segments) {
            by_id[seg.id] = &seg;
        }
    }
    const auto speech_in = [&in](const models::Segment& seg) {
        double speech = 0.0;
        if (in.transcript == nullptr) {
            return speech;
        }
        for (const auto& clip : in.transcript->clips) {
            if (clip.clip_id != seg.clip_id) {
                continue;
            }
            for (const auto& ts : clip.segments) {
                speech += std::max(0.0, std::min(ts.end_s, seg.end_s) - std::max(ts.start_s, seg.start_s));
            }
        }
        return speech;
    };
    std::size_t problems = 0;
    for (const auto& rs : render.segments) {
        const auto it = by_id.find(rs.id);
        const double length = rs.end_s - rs.start_s;
        if (it == by_id.end() || length <= st.rhythm.broll_max_s + kEps ||
            it->second->kind == models::SegmentKind::Narration || speech_in(*it->second) >= kSpeechShare * length) {
            continue;
        }
        if (rs.start_s >= render.duration_s - in.format->end_screen_s - kEps && in.format->end_screen_s > 0.0) {
            continue;  // the end screen covers it
        }
        ++problems;
        if (problems > kMaxListed) {
            continue;
        }
        const bool too_long = length > st.rhythm.static_max_s + kEps;
        r.add("ritme.broll", too_long ? FindingLevel::Red : FindingLevel::Yellow,
              std::format("Potongan tanpa suara bicara {} detik ({}) di {}; idealnya B-roll paling lama {:.0f} detik.",
                          seconds(length), rs.id, at_time(rs.start_s), st.rhythm.broll_max_s),
              "Pendekkan atau pecah potongan ini lewat travelcut plan-edit.", rs.start_s);
    }
    if (problems > kMaxListed) {
        r.add("ritme.broll", FindingLevel::Yellow, std::format("…dan {} potongan lain.", problems - kMaxListed));
    }
    if (problems == 0) {
        r.green("ritme.broll",
                std::format("Semua potongan tanpa bicara paling lama {:.0f} detik.", st.rhythm.broll_max_s));
    }
}

// ------------------------------------------------------------------ audio

void check_audio(Report& r, const QualityInputs& in) {
    const auto& a = in.standard.audio;
    if (!in.file.has_audio) {
        r.add("audio.loudness", FindingLevel::Red, "Video tidak punya suara.", "Render ulang video.");
        return;
    }
    if (!in.media.integrated_lufs || !std::isfinite(*in.media.integrated_lufs)) {
        r.add("audio.loudness", FindingLevel::Yellow, "Loudness tidak bisa diukur (suara hening?).",
              "Periksa suara video, lalu render ulang.");
    } else {
        const double i = *in.media.integrated_lufs;
        const double off = std::abs(i - a.target_lufs);
        const std::string msg = std::format("Loudness {:.1f} LUFS (target {:.0f}).", i, a.target_lufs);
        if (off > a.lufs_red_tolerance + 1e-9) {
            r.add("audio.loudness", FindingLevel::Red, msg, "Render ulang; render menyamakan loudness otomatis.");
        } else if (off > a.lufs_tolerance + 1e-9) {
            r.add("audio.loudness", FindingLevel::Yellow, msg, "Render ulang; render menyamakan loudness otomatis.");
        } else {
            r.green("audio.loudness", msg);
        }
    }
    if (in.media.true_peak_db && std::isfinite(*in.media.true_peak_db)) {
        const double tp = *in.media.true_peak_db;
        const std::string msg = std::format("True peak {:.1f} dBTP (maks {:.0f}).", tp, a.true_peak_max_db);
        if (tp > a.true_peak_red_db + 1e-9) {
            r.add("audio.true_peak", FindingLevel::Red, msg + " Suara akan pecah.",
                  "Render ulang; jika tetap, turunkan volume musik di music.json.");
        } else if (tp > a.true_peak_max_db + 1e-9) {
            r.add("audio.true_peak", FindingLevel::Yellow, msg, "Render ulang.");
        } else {
            r.green("audio.true_peak", msg);
        }
    }
    check_spans(r, "audio.hening", in.media.silent, a.silence_max_s, a.silence_red_s, "Hening",
                "Periksa bagian itu; potong lewat travelcut plan-edit atau tambahkan musik.",
                std::format("Tidak ada hening lebih dari {:.0f} detik.", a.silence_max_s));
    if (in.music != nullptr && !in.music->cues.empty()) {
        r.green("audio.ducking", "Musik otomatis diturunkan saat ada suara bicara.");
    } else {
        r.green("audio.ducking", "Video tanpa musik latar.");
    }
}

// ------------------------------------------------------------------ image

void check_image(Report& r, const QualityInputs& in) {
    const auto& im = in.standard.image;
    check_spans(r, "gambar.hitam", in.media.black, im.black_min_s, im.black_red_s, "Gambar hitam",
                "Cari potongan dengan footage gelap atau kosong di detik itu, ganti lewat travelcut plan-edit.",
                "Tidak ada gambar hitam.");
    check_spans(r, "gambar.beku", in.media.frozen, im.freeze_max_s, im.freeze_red_s, "Gambar beku",
                "Periksa footage di detik itu; ganti potongan lewat travelcut plan-edit.", "Tidak ada gambar beku.");
    const auto& f = in.file;
    if (f.width != in.expected_width || f.height != in.expected_height ||
        std::abs(f.fps - in.expected_fps) > kFpsTolerance) {
        r.add("gambar.resolusi", FindingLevel::Red,
              std::format("Video {}×{} {:.0f} fps, seharusnya {}×{} {:.0f} fps.", f.width, f.height, f.fps,
                          in.expected_width, in.expected_height, in.expected_fps),
              "Render ulang dengan travelcut render (tanpa --preview untuk versi upload).");
    } else {
        r.green("gambar.resolusi", std::format("{}×{} {:.0f} fps sesuai format.", f.width, f.height, f.fps));
    }
    std::size_t other_shape = 0;
    if (in.clips != nullptr) {
        std::set<std::string> used;
        for (const auto& s : in.render->segments) {
            used.insert(s.clip_id);
        }
        const double target = static_cast<double>(in.expected_width) / std::max(1, in.expected_height);
        for (const auto& c : in.clips->clips) {
            if (used.contains(c.id) && c.height > 0 &&
                std::abs(static_cast<double>(c.width) / c.height - target) / target > 0.02) {  // NOLINT
                ++other_shape;
            }
        }
    }
    r.green("gambar.latar_blur",
            other_shape == 0 ? std::string("Semua klip sudah sesuai bentuk video.")
                             : std::format("{} klip vertikal/beda rasio diberi latar blur otomatis.", other_shape));
}

// ------------------------------------------------------------------ text on screen

void check_text(Report& r, const QualityInputs& in) {
    const auto& render = *in.render;
    std::vector<models::TextPlacement> texts;
    std::ranges::copy_if(render.overlays, std::back_inserter(texts), [](const auto& o) { return o.kind != "logo"; });
    if (texts.empty()) {
        r.green("teks.area_aman", "Tidak ada teks di layar.");
        return;
    }
    const double end_screen_from = render.duration_s - render.end_screen_s;
    std::size_t bad_zone = 0;
    std::size_t bad_lines = 0;
    std::size_t bad_time = 0;
    std::size_t in_end = 0;
    for (const auto& o : texts) {
        const double w = std::max(1, render.width);
        const double h = std::max(1, render.height);
        if (in.safe_zone) {
            const auto& z = *in.safe_zone;
            if (o.x / w < z.left - 1e-3 || (o.x + o.width) / w > z.right + 1e-3 || o.y / h < z.top - 1e-3 ||
                (o.y + o.height) / h > z.bottom + 1e-3) {
                ++bad_zone;
                r.add("teks.area_aman", FindingLevel::Red,
                      std::format("Teks \"{}\" di {} keluar dari area aman dan bisa tertutup tombol YouTube.", o.text,
                                  at_time(o.from_s)),
                      "Pendekkan teks lokasi di rencana edit, atau sesuaikan data/safe_zones.yaml.", o.from_s);
            }
        }
        if (o.lines > in.standard.text.max_lines && !o.kind.starts_with("kartu")) {
            ++bad_lines;
            r.add("teks.baris", FindingLevel::Yellow,
                  std::format("Teks \"{}\" di {} memakai {} baris (maks {}).", o.text, at_time(o.from_s), o.lines,
                              in.standard.text.max_lines),
                  "Pendekkan teks lokasi lewat travelcut plan-edit.", o.from_s);
        }
        if (o.to_s - o.from_s + kEps < in.standard.text.min_duration_s) {
            ++bad_time;
            r.add("teks.durasi", FindingLevel::Yellow,
                  std::format("Teks \"{}\" di {} hanya tampil {} detik (min {:.0f}).", o.text, at_time(o.from_s),
                              seconds(o.to_s - o.from_s), in.standard.text.min_duration_s),
                  "Pakai potongan yang lebih panjang untuk teks lokasi.", o.from_s);
        }
        if (render.end_screen_s > 0.0 && o.to_s > end_screen_from + kEps) {
            ++in_end;
            r.add("teks.end_screen", FindingLevel::Yellow,
                  std::format("Teks \"{}\" di {} tampil di area end screen.", o.text, at_time(o.from_s)),
                  "Pindahkan teks lokasi ke potongan sebelum bagian akhir.", o.from_s);
        }
    }
    if (!in.safe_zone) {
        r.not_yet("teks.area_aman",
                  "Tidak ada peta area aman untuk rasio " + in.format->aspect + " di data/safe_zones.yaml.");
    } else if (bad_zone == 0) {
        r.green("teks.area_aman", std::format("{} teks di dalam area aman.", texts.size()));
    }
    if (bad_lines == 0) {
        r.green("teks.baris", std::format("Semua teks paling banyak {} baris.", in.standard.text.max_lines));
    }
    if (bad_time == 0) {
        r.green("teks.durasi", std::format("Semua teks tampil minimal {:.0f} detik.", in.standard.text.min_duration_s));
    }
    if (in_end == 0 && render.end_screen_s > 0.0) {
        r.green("teks.end_screen", "Tidak ada teks di area end screen.");
    }
}

// ------------------------------------------------------------------ subtitles

std::vector<std::string> words_of(std::string_view text) {
    std::vector<std::string> out;
    std::string word;
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0 || (static_cast<unsigned char>(c) & 0x80U) != 0U) {
            word += c;
        } else if (!word.empty()) {
            out.push_back(std::move(word));
            word.clear();
        }
    }
    if (!word.empty()) {
        out.push_back(std::move(word));
    }
    return out;
}

void check_subtitles(Report& r, const QualityInputs& in) {
    if (!in.srt) {
        r.add("subtitle.ada", FindingLevel::Yellow, "File subtitle .srt tidak ditemukan.",
              "Render ulang; subtitle dibuat otomatis dari transkrip.");
        return;
    }
    const auto& st = in.standard.subtitles;
    const auto cues = parse_srt(*in.srt);
    std::size_t long_lines = 0;
    std::size_t many_lines = 0;
    std::size_t overlaps = 0;
    std::optional<double> first_long;
    std::optional<double> first_many;
    std::optional<double> first_overlap;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const auto& c = cues[i];
        std::istringstream lines(c.text);
        int count = 0;
        for (std::string line; std::getline(lines, line);) {
            ++count;
            if (utf8_length(line) > static_cast<std::size_t>(st.max_chars_per_line)) {
                ++long_lines;
                first_long = first_long.value_or(c.start_s);
            }
        }
        if (count > st.max_lines) {
            ++many_lines;
            first_many = first_many.value_or(c.start_s);
        }
        if (i + 1 < cues.size() && cues[i + 1].start_s + 1e-3 < c.end_s) {
            ++overlaps;
            first_overlap = first_overlap.value_or(cues[i + 1].start_s);
        }
    }
    const std::string fix = "Perbaiki file .srt di folder output dengan editor teks, atau render ulang.";
    if (long_lines > 0) {
        r.add("subtitle.panjang", FindingLevel::Yellow,
              std::format("{} baris subtitle lebih dari {} karakter (pertama di {}).", long_lines,
                          st.max_chars_per_line, at_time(*first_long)),
              fix, first_long);
    } else {
        r.green("subtitle.panjang",
                std::format("Semua baris subtitle paling banyak {} karakter.", st.max_chars_per_line));
    }
    if (many_lines > 0) {
        r.add("subtitle.baris", FindingLevel::Yellow,
              std::format("{} subtitle lebih dari {} baris (pertama di {}).", many_lines, st.max_lines,
                          at_time(*first_many)),
              fix, first_many);
    } else {
        r.green("subtitle.baris", std::format("Semua subtitle paling banyak {} baris.", st.max_lines));
    }
    if (overlaps > 0) {
        r.add("subtitle.tumpang", FindingLevel::Yellow,
              std::format("{} subtitle tumpang tindih dengan berikutnya (pertama di {}).", overlaps,
                          at_time(*first_overlap)),
              fix, first_overlap);
    } else {
        r.green("subtitle.tumpang", "Tidak ada subtitle yang tumpang tindih.");
    }

    // Place names: written exactly as in the glossary.
    std::size_t misspelt = 0;
    for (const auto& c : cues) {
        const auto words = words_of(c.text);
        for (const auto& place : in.places) {
            const auto place_words = words_of(place);
            if (place_words.empty() || words.size() < place_words.size()) {
                continue;
            }
            std::string target;
            for (const auto& w : place_words) {
                target += (target.empty() ? "" : " ") + w;
            }
            for (std::size_t i = 0; i + place_words.size() <= words.size(); ++i) {
                std::string candidate;
                for (std::size_t k = 0; k < place_words.size(); ++k) {
                    candidate += (k == 0 ? "" : " ") + words[i + k];
                }
                if (candidate == target) {
                    continue;
                }
                const int distance = edit_distance(candidate, target);
                const bool same_letters = lower(candidate) == lower(target);
                constexpr std::size_t kMinNameLength = 5;
                if (same_letters || (distance <= st.place_max_typos && target.size() >= kMinNameLength &&
                                     lower(candidate.substr(0, 1)) == lower(target.substr(0, 1)))) {
                    ++misspelt;
                    if (misspelt <= kMaxListed) {
                        r.add("subtitle.nama_tempat", FindingLevel::Yellow,
                              std::format(R"(Subtitle di {} menulis "{}"; di kamus istilah: "{}".)", at_time(c.start_s),
                                          candidate, target),
                              "Perbaiki ejaannya di file .srt; tambahkan ke kamus istilah agar transkripsi "
                              "berikutnya benar.",
                              c.start_s);
                    }
                }
            }
        }
    }
    if (misspelt > kMaxListed) {
        r.add("subtitle.nama_tempat", FindingLevel::Yellow, std::format("…dan {} lagi.", misspelt - kMaxListed));
    }
    if (misspelt == 0) {
        r.green("subtitle.nama_tempat", in.places.empty() ? std::string("Kamus istilah belum berisi nama tempat.")
                                                          : std::string("Nama tempat sesuai kamus istilah."));
    }
}

// ------------------------------------------------------------------ chapters & titles

void check_youtube_text(Report& r, const QualityInputs& in) {
    const std::string regenerate = "Jalankan travelcut run <proyek> untuk membuat ulang judul dan chapter.";
    if (in.youtube == nullptr) {
        r.add("chapter.ada", FindingLevel::Yellow, "Judul, deskripsi, dan chapter belum dibuat.", regenerate);
        return;
    }
    const auto& yt = *in.youtube;
    const auto& st = in.standard.chapters;
    if (!yt.plan_hash.empty() && yt.plan_hash != in.render->plan_hash) {
        r.add("chapter.cocok", FindingLevel::Red, "Chapter dibuat untuk rencana edit lain, bukan video ini.",
              regenerate);
    } else if (yt.chapters.empty()) {
        r.add("chapter.jumlah", FindingLevel::Yellow,
              std::format("Video tanpa chapter (butuh minimal {} bab yang masing-masing {:.0f} detik).", st.min_count,
                          st.min_length_s),
              "Boleh diabaikan untuk video pendek.");
    } else {
        bool ok = true;
        if (yt.chapters.front().time_s > kEps) {
            ok = false;
            r.add("chapter.awal", FindingLevel::Red, "Chapter pertama tidak dimulai di 0:00.", regenerate);
        }
        if (static_cast<int>(yt.chapters.size()) < st.min_count) {
            ok = false;
            r.add("chapter.jumlah", FindingLevel::Red,
                  std::format("Hanya {} chapter; YouTube butuh minimal {}.", yt.chapters.size(), st.min_count),
                  regenerate);
        }
        for (std::size_t i = 0; i < yt.chapters.size(); ++i) {
            const double end = i + 1 < yt.chapters.size() ? yt.chapters[i + 1].time_s : in.render->duration_s;
            if (end - yt.chapters[i].time_s + kEps < st.min_length_s) {
                ok = false;
                r.add("chapter.panjang", FindingLevel::Red,
                      std::format("Chapter \"{}\" hanya {} detik (min {:.0f}).", yt.chapters[i].title,
                                  seconds(end - yt.chapters[i].time_s), st.min_length_s),
                      "Hapus atau gabungkan chapter itu di deskripsi sebelum upload.", yt.chapters[i].time_s);
            }
            if (end > in.render->duration_s + 1.0) {
                ok = false;
                r.add("chapter.cocok", FindingLevel::Red,
                      std::format("Chapter \"{}\" di luar durasi video.", yt.chapters[i].title), regenerate);
            }
        }
        if (ok) {
            r.green("chapter.aturan", std::format("{} chapter, dimulai 0:00, masing-masing ≥ {:.0f} detik.",
                                                  yt.chapters.size(), st.min_length_s));
        }
    }

    const auto& t = in.standard.title;
    if (yt.titles.empty()) {
        r.add("judul.ada", FindingLevel::Red, "Belum ada pilihan judul.", regenerate);
        return;
    }
    bool titles_ok = true;
    for (const auto& title : yt.titles) {
        const auto len = utf8_length(title);
        if (len > static_cast<std::size_t>(t.max_chars_red)) {
            titles_ok = false;
            r.add("judul.panjang", FindingLevel::Red,
                  std::format("Judul \"{}\" {} karakter (YouTube maks {}).", title, len, t.max_chars_red),
                  "Pendekkan judul di youtube.txt sebelum upload.");
        } else if (len > static_cast<std::size_t>(t.max_chars)) {
            titles_ok = false;
            r.add("judul.panjang", FindingLevel::Yellow,
                  std::format("Judul \"{}\" {} karakter; di HP terpotong setelah ±{}.", title, len, t.max_chars),
                  "Pakai judul yang lebih pendek atau pindahkan kata kunci ke depan.");
        }
        if (in.places.empty()) {
            continue;
        }
        std::size_t position = std::string::npos;  // characters before the first place name
        const auto title_lower = lower(title);
        for (const auto& place : in.places) {
            if (const auto p = title_lower.find(lower(place)); p != std::string::npos) {
                position = std::min(position, utf8_length(std::string_view(title).substr(0, p)));
            }
        }
        if (position != std::string::npos && position > static_cast<std::size_t>(t.keyword_max_position)) {
            titles_ok = false;
            r.add("judul.kata_kunci", FindingLevel::Yellow,
                  std::format(R"(Nama tempat di judul "{}" baru muncul di karakter ke-{}.)", title, position + 1),
                  "Pindahkan nama tempat ke awal judul.");
        }
    }
    if (titles_ok) {
        r.green("judul.panjang",
                std::format("{} pilihan judul, paling panjang {} karakter.", yt.titles.size(), t.max_chars));
    }
}

// ------------------------------------------------------------------ thumbnails

void check_thumbnail_style(Report& r, const QualityInputs& in);

void check_thumbnails(Report& r, const QualityInputs& in) {
    const std::string regenerate = "Hapus thumbnails.json lalu jalankan travelcut run <proyek>.";
    if (in.thumbnails == nullptr) {
        r.add("thumbnail.ada", FindingLevel::Yellow, "Thumbnail belum dibuat.", "Jalankan travelcut run <proyek>.");
        return;
    }
    if (!in.thumbnails->plan_hash.empty() && in.thumbnails->plan_hash != in.render->plan_hash) {
        r.add("thumbnail.cocok", FindingLevel::Yellow, "Thumbnail dibuat untuk rencana edit lain.", regenerate);
    }
    const auto& st = in.standard.thumbnail;
    bool ok = true;
    bool readable_known = false;
    for (const auto& f : in.thumbnail_facts) {
        const std::string name = f.file.substr(f.file.find_last_of('/') + 1);
        if (!f.exists) {
            ok = false;
            r.add("thumbnail.ada", FindingLevel::Red, name + " tidak ditemukan.", regenerate);
            continue;
        }
        if (f.width != st.width || f.height != st.height) {
            ok = false;
            r.add("thumbnail.ukuran", FindingLevel::Red,
                  std::format("{} berukuran {}×{}, seharusnya {}×{}.", name, f.width, f.height, st.width, st.height),
                  regenerate);
        }
        if (f.bytes > st.max_bytes) {
            ok = false;
            r.add("thumbnail.ukuran", FindingLevel::Red,
                  std::format("{} {:.1f} MB; YouTube menerima paling besar {:.0f} MB.", name,
                              static_cast<double>(f.bytes) / 1048576.0,        // NOLINT
                              static_cast<double>(st.max_bytes) / 1048576.0),  // NOLINT
                  "Simpan ulang sebagai JPEG dengan kualitas lebih rendah.");
        }
        if (const auto words = words_of(f.text).size(); words > static_cast<std::size_t>(st.max_words)) {
            ok = false;
            r.add("thumbnail.kata", FindingLevel::Yellow,
                  std::format("Teks {} \"{}\" {} kata (maks {}).", name, f.text, words, st.max_words),
                  "Pendekkan teks thumbnail.");
        }
        if (f.contrast) {
            readable_known = true;
            const std::string msg = std::format("Teks {} saat diperkecil ke lebar {} px: kontras {:.1f}", name,
                                                st.small_width, *f.contrast);
            if (*f.contrast < st.min_contrast_red) {
                ok = false;
                r.add("thumbnail.terbaca", FindingLevel::Red, msg + ", sulit dibaca di HP.",
                      "Pilih thumbnail lain atau ganti warna teks di style.yaml.");
            } else if (*f.contrast < st.min_contrast) {
                ok = false;
                r.add("thumbnail.terbaca", FindingLevel::Yellow,
                      msg + std::format(" (disarankan ≥ {:.1f}).", st.min_contrast),
                      "Pilih thumbnail lain atau ganti warna teks di style.yaml.");
            }
        }
        if (f.text_height && *f.text_height < st.min_text_height_px) {
            ok = false;
            r.add("thumbnail.terbaca", FindingLevel::Yellow,
                  std::format("Teks {} hanya {:.0f} px tingginya di daftar video HP.", name, *f.text_height),
                  "Pakai teks yang lebih pendek agar hurufnya lebih besar.");
        }
    }
    if (!readable_known) {
        r.not_yet("thumbnail.terbaca",
                  "Posisi teks thumbnail belum tercatat; buat ulang thumbnail untuk memeriksanya.");
    }
    if (ok) {
        r.green("thumbnail.aturan", std::format("{} thumbnail {}×{}, teks pendek dan terbaca saat diperkecil.",
                                                in.thumbnail_facts.size(), st.width, st.height));
    }
    check_thumbnail_style(r, in);
}

void check_thumbnail_style(Report& r, const QualityInputs& in) {
    if (in.thumbnails == nullptr || !in.thumbnails->brand) {
        r.not_yet("thumbnail.gaya", "Thumbnail dibuat sebelum ada folder brand; buat ulang untuk memeriksanya.");
        return;
    }
    const auto& brand = *in.thumbnails->brand;
    bool ok = true;
    if (brand.font.empty()) {
        ok = false;
        r.add("thumbnail.gaya", FindingLevel::Yellow,
              "Thumbnail memakai font bawaan, bukan font channel; gaya antar video jadi kurang dikenali.",
              "Unggah font OFL beserta lisensinya di halaman Brand, pilih sebagai font judul, lalu buat ulang "
              "thumbnail.");
    }
    if (!brand.logo) {
        ok = false;
        r.add("thumbnail.gaya", FindingLevel::Yellow, "Thumbnail tanpa logo channel.",
              "Simpan logo.png di halaman Brand, lalu buat ulang thumbnail.");
    }
    if (ok) {
        r.green("thumbnail.gaya", "Thumbnail memakai font " + brand.font + " dan logo channel dari folder brand.");
    }
}

// ------------------------------------------------------------------ rights, privacy, end screen

void check_rights(Report& r, const QualityInputs& in) {
    if (in.music == nullptr || in.music->cues.empty()) {
        r.green("hak.lisensi_musik", "Video tanpa musik latar.");
    } else {
        std::set<std::string> seen;
        bool ok = true;
        for (const auto& cue : in.music->cues) {
            if (!seen.insert(cue.track_id).second) {
                continue;
            }
            const models::MusicTrack* track = nullptr;
            if (in.library != nullptr) {
                for (const auto& t : in.library->tracks) {
                    if (t.id == cue.track_id) {
                        track = &t;
                    }
                }
            }
            if (track == nullptr) {
                ok = false;
                r.add("hak.lisensi_musik", FindingLevel::Red, "Lagu " + cue.track_id + " tidak ada di Bank Musik.",
                      "Pilih lagu lagi: travelcut run <proyek> --from music, lalu render ulang.");
                continue;
            }
            const auto proof = in.proof_exists.find(track->id);
            const auto license = check_license_fields(
                *track, proof != in.proof_exists.end() ? proof->second : !track->proof_file.empty());
            if (!license.complete()) {
                ok = false;
                std::string missing;
                for (const auto& m : license.missing) {
                    missing += (missing.empty() ? "" : ", ") + m;
                }
                r.add("hak.lisensi_musik", FindingLevel::Red,
                      std::format("Lisensi lagu \"{}\" belum lengkap: {}.", track->title, missing),
                      "Lengkapi di halaman Bank Musik (atau travelcut music license), lalu jalankan ulang tahap "
                      "music dan render.");
            }
            for (const auto& w : license.warnings) {
                ok = false;
                r.add("hak.lisensi_musik", FindingLevel::Yellow, std::format("Lagu \"{}\": {}", track->title, w),
                      "Ganti lagu ini di Bank Musik jika syaratnya tidak cocok dengan channel.");
            }
        }
        if (ok) {
            r.green("hak.lisensi_musik", "Semua lagu punya sumber, lisensi, URL, bukti, dan teks kredit.");
        }
    }
    if (in.file.has_location) {
        r.add("privasi.gps", FindingLevel::Red, "File video masih berisi koordinat GPS.",
              "Render ulang dengan travelcut render; metadata dihapus otomatis.");
    } else {
        r.green("privasi.gps", "Tidak ada koordinat GPS di file video.");
    }
    r.not_yet("privasi.blur", "Area blur (wajah orang lain, plat nomor) tersedia mulai Fase 7C.");
}

void check_end_screen(Report& r, const QualityInputs& in) {
    const double need = in.format->end_screen_s;
    if (need <= 0.0) {
        r.not_yet("akhir.end_screen", "Format " + in.format->id + " tanpa end screen.");
        return;
    }
    const auto& render = *in.render;
    const double last = render.sections.empty() ? 0.0 : render.sections.back().end_s - render.sections.back().start_s;
    if (render.duration_s + kEps < need || last + kEps < need) {
        r.add("akhir.end_screen", FindingLevel::Red,
              std::format("Bagian terakhir hanya {} detik; {:.0f} detik terakhir dibutuhkan untuk end screen.",
                          seconds(last), need),
              "Panjangkan bagian penutup lewat travelcut plan-edit, lalu render ulang.",
              render.sections.empty() ? std::nullopt : std::optional<double>(render.sections.back().start_s));
    } else if (render.end_screen_s + kEps < need) {
        r.add("akhir.end_screen", FindingLevel::Yellow,
              std::format("{:.0f} detik terakhir belum diberi latar end screen.", need),
              "Render ulang dengan versi TravelCut ini.");
    } else {
        r.green("akhir.end_screen", std::format("{:.0f} detik terakhir siap untuk end screen.", need));
    }
}

}  // namespace

int edit_distance(std::string_view a_in, std::string_view b_in) {
    const auto a = lower(a_in);
    const auto b = lower(b_in);
    std::vector<int> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        row[j] = static_cast<int>(j);
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        int diagonal = row[0];
        row[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int above = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = above;
        }
    }
    return row[b.size()];
}

std::vector<Finding> check_quality(const QualityInputs& in) {
    Report r(*in.render);
    check_hook_and_rhythm(r, in);
    check_audio(r, in);
    check_image(r, in);
    check_text(r, in);
    check_subtitles(r, in);
    check_youtube_text(r, in);
    check_thumbnails(r, in);
    check_rights(r, in);
    check_end_screen(r, in);
    return r.take();
}

std::string quality_report_text(const models::QualityReport& report, bool color) {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> groups = {
        {"Hook", {"hook"}},           {"Ritme", {"ritme"}},
        {"Audio", {"audio"}},         {"Gambar", {"gambar"}},
        {"Teks di layar", {"teks"}},  {"Subtitle", {"subtitle"}},
        {"Chapter", {"chapter"}},     {"Judul", {"judul"}},
        {"Thumbnail", {"thumbnail"}}, {"Hak & privasi", {"hak", "privasi"}},
        {"Akhir video", {"akhir"}}};
    const auto paint = [color](FindingLevel level, std::string_view text) {
        if (!color) {
            return std::string(text);
        }
        const char* code = "\033[90m";
        switch (level) {
        case FindingLevel::Green:
            code = "\033[32m";
            break;
        case FindingLevel::Yellow:
            code = "\033[33m";
            break;
        case FindingLevel::Red:
            code = "\033[31m";
            break;
        case FindingLevel::NotApplicable:
            break;
        }
        return std::string(code) + std::string(text) + "\033[0m";
    };
    const auto symbol = [](FindingLevel level) {
        switch (level) {
        case FindingLevel::Green:
            return "✔";
        case FindingLevel::Yellow:
            return "!";
        case FindingLevel::Red:
            return "✖";
        case FindingLevel::NotApplicable:
            break;
        }
        return "–";
    };
    const auto rank = [](FindingLevel level) {
        switch (level) {
        case FindingLevel::Red:
            return 0;
        case FindingLevel::Yellow:
            return 1;
        case FindingLevel::Green:
            return 2;
        case FindingLevel::NotApplicable:
            break;
        }
        return 3;
    };
    std::string out = "Pemeriksa kualitas: " + report.render_path + (report.preview ? " (preview)" : "") + "\n";
    for (const auto& [title, prefixes] : groups) {
        std::vector<const Finding*> items;
        for (const auto& f : report.findings) {
            if (std::ranges::find(prefixes, f.rule.substr(0, f.rule.find('.'))) != prefixes.end()) {
                items.push_back(&f);
            }
        }
        std::ranges::stable_sort(items, [&](const auto* a, const auto* b) { return rank(a->level) < rank(b->level); });
        if (!items.empty()) {
            out += "\n" + title + "\n";
        }
        for (const auto* f : items) {
            out += "  " + paint(f->level, symbol(f->level)) + " " + f->message;
            if (f->time_s) {
                out += " [" + chapter_timestamp(*f->time_s) + (f->section_id ? ", " + *f->section_id : "") + "]";
            }
            out += "\n";
            if (!f->fix.empty() && (f->level == FindingLevel::Red || f->level == FindingLevel::Yellow)) {
                out += "      → " + f->fix + "\n";
            }
        }
    }
    const auto c = count_findings(report.findings);
    out += std::format("\nRingkasan: {} hijau, {} kuning, {} merah, {} belum berlaku.\n", c.green, c.yellow, c.red,
                       c.not_applicable);
    if (report.preview) {
        out += "Ini hasil pemeriksaan versi preview. Periksa versi akhir sebelum upload: travelcut check <proyek>.\n";
    } else if (c.red > 0) {
        out += "Perbaiki semua yang merah sebelum upload; status siap_upload baru bisa dipasang setelah itu.\n";
    } else {
        out += "Video lolos pemeriksa kualitas. Tandai siap upload dengan: travelcut status <proyek> siap_upload\n";
    }
    return out;
}

FindingCounts count_findings(const std::vector<Finding>& findings) {
    FindingCounts c;
    for (const auto& f : findings) {
        switch (f.level) {
        case FindingLevel::Green:
            ++c.green;
            break;
        case FindingLevel::Yellow:
            ++c.yellow;
            break;
        case FindingLevel::Red:
            ++c.red;
            break;
        case FindingLevel::NotApplicable:
            ++c.not_applicable;
            break;
        }
    }
    return c;
}

}  // namespace tc
