// travelcut: command-line interface. Commands are thin wrappers over travelcut_core.

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

#include <spdlog/spdlog.h>
#include <CLI/CLI.hpp>

#if defined(_WIN32)
#include <io.h>
#define TC_ISATTY(fd) _isatty(fd)
#define TC_STDOUT_FD 1
#else
#include <unistd.h>
#define TC_ISATTY(fd) isatty(fd)
#define TC_STDOUT_FD STDOUT_FILENO
#endif

#include "cli/CliText.hpp"
#include "cli/Commands.hpp"
#include "core/Config.hpp"
#include "core/Diagnose.hpp"
#include "core/Doctor.hpp"
#include "core/Logging.hpp"
#include "core/Paths.hpp"
#include "core/Version.hpp"
#include "core/WorkTime.hpp"
#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"

namespace fs = std::filesystem;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitProblem = 1;
constexpr int kExitUsage = 2;

void print_error(const tc::Error& error) {
    std::cerr << "Kesalahan: " << error.message << "\n";
    if (!error.detail.empty()) {
        spdlog::debug("detail: {}", error.detail);
    }
}

// Resolves <DATA>, creates its layout and copies the defaults on first run.
std::optional<tc::Paths> prepare_data_dir(const std::string& data_dir_option) {
    const std::optional<fs::path> override =
        data_dir_option.empty() ? std::nullopt : std::optional<fs::path>(data_dir_option);
    auto root = tc::resolve_data_dir(override, tc::current_platform(), tc::system_env());
    if (!root) {
        print_error(root.error());
        return std::nullopt;
    }
    tc::Paths paths(*root);
    if (auto layout = paths.ensure_layout(); !layout) {
        print_error(layout.error());
        return std::nullopt;
    }
    auto copied = paths.install_defaults(tc::embedded::defaults_files());
    if (!copied) {
        print_error(copied.error());
        return std::nullopt;
    }
    if (!copied->empty()) {
        std::cerr << "Folder data disiapkan di " << paths.root().string() << " (" << copied->size()
                  << " file bawaan disalin).\n";
    }
    return paths;
}

tc::DoctorReport doctor_report(const tc::Config& config, const tc::Paths& paths) {
    tc::ReprocProcessRunner process;
    tc::CprHttpClient http;
    const tc::SystemProbe system;
    return tc::run_doctor(config, paths, tc::DoctorDeps{process, http, system});
}

fs::path home_dir() {
    const auto env = tc::system_env();
    if (auto home = env("HOME")) {
        return *home;
    }
    if (auto profile = env("USERPROFILE")) {
        return *profile;
    }
    return {};
}

}  // namespace

int main(int argc, char** argv) {
    CLI::App app{
        "TravelCut: editor video otomatis untuk channel YouTube liburan keluarga.\n"
        "Panduan lengkap ada di docs/panduan/.",
        "travelcut"};
    tc::cli::localize(app);
    app.set_version_flag("--version", std::string("travelcut ") + tc::kVersion, "Tampilkan versi program lalu keluar");
    app.require_subcommand(1);
    app.fallthrough();

    bool verbose = false;
    std::string data_dir;
    app.add_flag("-v,--verbose", verbose,
                 "Tampilkan detail proses, termasuk setiap perintah eksternal yang dijalankan");
    app.add_option("--data-dir", data_dir,
                   "Lokasi folder data pengguna. Bawaan: ~/.local/share/travelcut (Linux), %APPDATA%\\TravelCut "
                   "(Windows), ~/Library/Application Support/TravelCut (macOS). Bisa juga diatur lewat variabel "
                   "TRAVELCUT_DATA_DIR");

    auto* doctor = app.add_subcommand(
        "doctor",
        "Periksa kesiapan sistem: FFmpeg, ImageMagick 7, Ollama dan modelnya, model whisper, GPU, RAM, "
        "dan ruang disk. Hasilnya hijau (siap), kuning (boleh lanjut), atau merah (harus diperbaiki)");
    doctor->group("PERINTAH");
    bool doctor_json = false;
    doctor->add_flag("--json", doctor_json, "Cetak hasil dalam format JSON");
    tc::cli::localize(*doctor);

    auto* diagnose = app.add_subcommand(
        "diagnose",
        "Buat paket diagnosis (.zip) berisi log, pengaturan, dan versi alat untuk melaporkan masalah. "
        "Footage, audio, transkrip, dan data pribadi TIDAK ikut; nama keluarga dan path rumah disensor");
    diagnose->group("PERINTAH");
    std::string diagnose_project;
    std::string diagnose_out;
    diagnose->add_option("project", diagnose_project, "ID proyek yang lognya ikut disertakan (opsional)");
    diagnose->add_option("-o,--out", diagnose_out, "File .zip tujuan, misalnya ~/diagnosis-travelcut.zip")->required();
    tc::cli::localize(*diagnose);

    tc::cli::NewArgs new_args;
    auto* new_cmd = app.add_subcommand("new",
                                       "Buat proyek baru dari folder footage satu trip. Folder footage hanya "
                                       "dibaca dan tidak pernah diubah");
    new_cmd->group("PERINTAH");
    new_cmd->add_option("project", new_args.project, "ID proyek: huruf kecil, angka, - atau _, misalnya pantai-2026-07")
        ->required();
    new_cmd->add_option("-i,--input", new_args.inputs, "Folder footage (boleh lebih dari satu)")->required();
    new_cmd->add_option("--nama", new_args.name, "Nama proyek yang mudah dibaca, misalnya \"Pantai Juli 2026\"");
    new_cmd->add_option("--format", new_args.format, "Format video utama")->capture_default_str();
    new_cmd->add_option("--tema", new_args.theme, "Tema trip: pantai, pegunungan, atau lainnya")->capture_default_str();
    new_cmd->add_flag("--santai", new_args.casual, "Trip santai (tanpa syuting penuh)");
    new_cmd->add_option("--tambahan", new_args.extra_formats,
                        "Format tambahan dari footage yang sama, misalnya shorts (3 video 9:16). Boleh diulang");
    tc::cli::localize(*new_cmd);

    tc::cli::RunArgs run_args;
    std::string stage_list;
    for (const auto& s : tc::cli::pipeline_stage_names()) {
        stage_list += (stage_list.empty() ? "" : ", ") + s;
    }
    auto* run_cmd = app.add_subcommand(
        "run",
        "Jalankan pipeline proyek. Tahap yang sudah selesai dilewati; tekan Ctrl+C untuk berhenti dengan aman "
        "lalu lanjutkan nanti. Tahap saat ini: " +
            stage_list);
    run_cmd->group("PERINTAH");
    run_cmd->add_option("project", run_args.project, "ID proyek")->required();
    run_cmd->add_option("--from", run_args.from,
                        "Ulangi tahap ini dari awal (hasil lamanya diabaikan), lalu jalankan tahap sesudahnya");
    run_cmd->add_option("--to", run_args.to, "Berhenti setelah tahap ini");
    tc::cli::localize(*run_cmd);

    tc::cli::ClockArgs clock_args;
    auto* clock_cmd = app.add_subcommand(
        "clock", "Lihat dan atur selisih jam tiap kamera agar urutan klip dari beberapa perangkat benar");
    clock_cmd->group("PERINTAH");
    clock_cmd->add_option("project", clock_args.project, "ID proyek")->required();
    clock_cmd->add_option(
        "--set", clock_args.set,
        "Atur selisih jam satu perangkat: \"<perangkat>=<selisih>\", misalnya \"GoPro HERO9=+1:00:00\" "
        "(jam GoPro 1 jam terlambat) atau \"GoPro HERO9=-90\" (detik)");
    clock_cmd
        ->add_option("--match", clock_args.match,
                     "Samakan satu momen yang terekam dua kamera: <klip acuan>@<detik> <klip lain>@<detik>. "
                     "Selisih jam perangkat klip kedua dihitung otomatis")
        ->expected(2);
    tc::cli::localize(*clock_cmd);

    tc::cli::RenderArgs render_args;
    auto* render_cmd = app.add_subcommand(
        "render", "Render video dari rencana edit: pilih musik, potong, gabung, normalisasi suara ke -14 LUFS");
    render_cmd->group("PERINTAH");
    render_cmd->add_option("project", render_args.project, "ID proyek")->required();
    render_cmd->add_flag("--preview", render_args.preview,
                         "Render cepat 640x360 untuk dicek dulu (hasil: output/<proyek>.<format>.preview.mp4)");
    render_cmd->add_option("--format", render_args.format,
                           "Video yang dirender: id format (shorts = semua Shorts) atau output (shorts-2). "
                           "Bawaan: semua format proyek");
    render_cmd->add_flag("--subtitle", render_args.subtitles,
                         "Bakar subtitle ke dalam video (bawaan: hanya file .srt di samping video)");
    tc::cli::localize(*render_cmd);

    tc::cli::CheckArgs check_args;
    auto* check_cmd = app.add_subcommand(
        "check", "Periksa video hasil render terhadap standar kualitas (laporan hijau/kuning/merah)");
    check_cmd->group("PERINTAH");
    check_cmd->add_option("project", check_args.project, "ID proyek")->required();
    check_cmd->add_flag("--preview", check_args.preview, "Periksa video preview, bukan video akhir");
    check_cmd->add_option(
        "--format", check_args.format,
        "Video yang diperiksa: id format atau output, misalnya shorts-1 (bawaan: format utama proyek)");
    check_cmd->add_flag("--json", check_args.json, "Tampilkan laporan dalam format JSON");
    tc::cli::localize(*check_cmd);

    tc::cli::ShotListArgs shot_args;
    auto* shot_cmd = app.add_subcommand(
        "shotlist", "Buat shot list (daftar shot yang perlu direkam) dari brief trip, sebelum berangkat");
    shot_cmd->group("PERINTAH");
    shot_cmd->add_option("project", shot_args.project, "ID proyek");
    shot_cmd->add_option("--brief", shot_args.brief_file,
                         "File brief (YAML/JSON) yang disimpan dulu. Lihat contohnya dengan --contoh-brief");
    shot_cmd->add_flag("--tanpa-ai", shot_args.no_ai, "Pakai template saja tanpa penyesuaian AI (cepat, tanpa Ollama)");
    shot_cmd->add_flag("--tampil", shot_args.show, "Hanya tampilkan shot list yang tersimpan (beserta centangnya)");
    shot_cmd->add_flag("--ulang", shot_args.again, "Buat ulang walaupun brief tidak berubah (centang tetap dibawa)");
    shot_cmd->add_flag("--contoh-brief", shot_args.example, "Tampilkan contoh isi brief.yaml lalu keluar");
    tc::cli::localize(*shot_cmd);

    tc::cli::GapsArgs gaps_args;
    auto* gaps_cmd = app.add_subcommand(
        "gaps", "Evaluasi footage terhadap shot list: apa yang sudah ada, perlu diulang, dan saran untuk besok");
    gaps_cmd->group("PERINTAH");
    gaps_cmd->add_option("project", gaps_args.project, "ID proyek (footage harus sudah dianalisis)")->required();
    gaps_cmd->add_flag("--tanpa-ai", gaps_args.no_ai,
                       "Cocokkan berdasarkan jenis shot saja, tanpa AI (cepat, tanpa Ollama)");
    gaps_cmd->add_flag("--json", gaps_args.json, "Tampilkan laporan dalam format JSON");
    tc::cli::localize(*gaps_cmd);

    std::string status_project;
    std::string status_value;
    std::string status_date;
    auto* status_cmd = app.add_subcommand("status", "Tampilkan atau ubah status proyek");
    status_cmd->group("PERINTAH");
    status_cmd->add_option("project", status_project, "ID proyek")->required();
    status_cmd->add_option("status", status_value,
                           "Status baru: rencana, direkam, diedit, siap_upload, terjadwal, atau tayang. Kosongkan "
                           "untuk melihat status sekarang");
    status_cmd->add_option("--tanggal", status_date,
                           "Tanggal tayang YYYY-MM-DD; wajib untuk status terjadwal (contoh: --tanggal 2027-01-02)");
    tc::cli::localize(*status_cmd);

    tc::cli::ScheduleArgs schedule_args;
    auto* schedule_cmd = app.add_subcommand(
        "schedule", "Tampilkan atau ubah jadwal proyek: tanggal trip, tanggal tayang, dan tipe trip");
    schedule_cmd->group("PERINTAH");
    schedule_cmd->add_option("project", schedule_args.project, "ID proyek")->required();
    schedule_cmd->add_option("--trip-mulai", schedule_args.trip_start, "Hari pertama trip, YYYY-MM-DD");
    schedule_cmd->add_option("--trip-selesai", schedule_args.trip_end, "Hari terakhir trip, YYYY-MM-DD");
    schedule_cmd->add_option("--tayang", schedule_args.upload,
                             "Rencana tanggal tayang YYYY-MM-DD, atau \"kosong\" untuk menghapusnya");
    schedule_cmd->add_option("--tipe", schedule_args.trip_type,
                             "Tipe trip: syuting_penuh, atau santai (shot list ringkas, Shorts saja)");
    tc::cli::localize(*schedule_cmd);

    tc::cli::CalendarArgs calendar_args;
    auto* calendar_cmd = app.add_subcommand(
        "calendar", "Kalender konten: bank video, slot tayang, agenda bulan ini, dan pengingat lembut");
    calendar_cmd->group("PERINTAH");
    calendar_cmd->add_option("--bulan", calendar_args.month, "Bulan yang ditampilkan, YYYY-MM (bawaan: bulan ini)");
    calendar_cmd->add_flag("--json", calendar_args.json, "Tampilkan dalam format JSON (termasuk jam kerja per video)");
    tc::cli::localize(*calendar_cmd);

    tc::cli::MusicArgs music_args;
    auto* music_cmd = app.add_subcommand(
        "music", "Bank Musik: impor lagu dari music/inbox/, isi lisensi, mood, dan saran lagu yang perlu dicari");
    music_cmd->group("PERINTAH");
    music_cmd->require_subcommand(1);
    tc::cli::localize(*music_cmd);
    auto* music_import = music_cmd->add_subcommand(
        "import", "Proses lagu baru di music/inbox/: analisis tempo, energi, loudness, vokal, lalu label mood");
    music_import->add_flag("--tanpa-ai", music_args.no_ai, "Mood dari pengukuran saja, tanpa AI");
    auto* music_list = music_cmd->add_subcommand("list", "Daftar lagu, status lisensi, dan stok per mood");
    music_list->add_flag("--json", music_args.json, "Tampilkan dalam format JSON");
    auto* music_edit = music_cmd->add_subcommand("edit", "Ubah judul, artis, mood, bagian cerita, atau vokal lagu");
    music_edit->add_option("lagu", music_args.track, "ID lagu (lihat travelcut music list)")->required();
    music_edit->add_option("--judul", music_args.title, "Judul lagu");
    music_edit->add_option("--artis", music_args.artist, "Nama artis");
    music_edit->add_option("--mood", music_args.moods, "Mood, dipisah koma (dari daftar di config.yaml bagian music)");
    music_edit->add_option("--bagian", music_args.story_parts, "Bagian cerita yang cocok, dipisah koma");
    music_edit->add_option("--vokal", music_args.vocal, "Ada vokal? ya, tidak, atau otomatis");
    auto* music_license =
        music_cmd->add_subcommand("license", "Isi data lisensi lagu (wajib lengkap sebelum lagu bisa dipakai)");
    music_license->add_option("lagu", music_args.track, "ID lagu (lihat travelcut music list)")->required();
    music_license->add_option("--sumber", music_args.source,
                              "Sumber: youtube_audio_library, ncs, pixabay, fma, incompetech, atau lainnya");
    music_license->add_option("--nama-sumber", music_args.source_name, "Nama situs jika --sumber lainnya");
    music_license->add_option("--lisensi", music_args.license, "Jenis lisensi, misalnya \"CC BY 4.0\"");
    music_license->add_option("--url", music_args.url, "URL halaman lagu tempat mengunduh (https://...)");
    music_license->add_option("--bukti", music_args.proof,
                              "File bukti lisensi (tangkapan layar, PDF); disalin ke samping lagu");
    music_license->add_option("--kredit", music_args.credit, "Teks kredit untuk deskripsi video");
    auto* music_label = music_cmd->add_subcommand("label", "Minta AI memberi label mood lagi untuk satu lagu");
    music_label->add_option("lagu", music_args.track, "ID lagu")->required();
    auto* music_report = music_cmd->add_subcommand(
        "report", "Laporan stok per mood, lagu yang sering dipakai, dan saran lagu yang perlu dicari");
    music_report->add_flag("--tanpa-ai", music_args.no_ai, "Saran dari daftar mood saja, tanpa AI");
    for (auto* sub : {music_import, music_list, music_edit, music_license, music_label, music_report}) {
        tc::cli::localize(*sub);
    }

    tc::cli::NarrationArgs narration_args;
    auto* narration_cmd = app.add_subcommand(
        "narration", "Narasi: impor rekaman suara, bersihkan noise, samakan level, dan tempatkan di rencana edit");
    narration_cmd->group("PERINTAH");
    narration_cmd->require_subcommand(1);
    tc::cli::localize(*narration_cmd);
    const auto add_project = [&](CLI::App* sub) {
        sub->add_option("project", narration_args.project, "ID proyek")->required();
    };
    const auto add_take = [&](CLI::App* sub) {
        sub->add_option("rekaman", narration_args.take, "ID rekaman, misalnya intro-1 (lihat narration list)")
            ->required();
    };
    auto* narration_import = narration_cmd->add_subcommand(
        "import",
        "Impor file rekaman (m4a, webm, ogg, wav, mp3): peredam noise lalu level disamakan dengan suara klip");
    add_project(narration_import);
    narration_import->add_option("file", narration_args.file, "File rekaman")->required()->check(CLI::ExistingFile);
    narration_import->add_option("--tempat", narration_args.slot, "intro, rekap_biaya, penutup, atau lainnya");
    narration_import->add_option("--label", narration_args.label, "Catatan singkat, misalnya \"sambutan\"");
    narration_import->add_option("--filter", narration_args.filter,
                                 "Peredam noise: afftdn (bawaan), arnndn (butuh file .rnnn di folder models), tanpa");
    auto* narration_list = narration_cmd->add_subcommand("list", "Daftar rekaman narasi dan tempatnya di rencana edit");
    add_project(narration_list);
    narration_list->add_option("--format", narration_args.format, "Format video (bawaan: format proyek)");
    auto* narration_place = narration_cmd->add_subcommand(
        "place", "Tempatkan narasi di rencana edit; gambarnya diambil dari klip tanpa obrolan");
    add_project(narration_place);
    add_take(narration_place);
    narration_place->add_option("--format", narration_args.format, "Format video (bawaan: format proyek)");
    narration_place->add_option("--bagian", narration_args.section, "ID bagian cerita (bawaan: sesuai tempat rekaman)");
    narration_place->add_option("--posisi", narration_args.position, "Urutan di dalam bagian, mulai dari 1");
    narration_place->add_option("--klip", narration_args.clip, "Klip untuk gambarnya (bawaan: dipilih otomatis)");
    narration_place->add_option("--mulai", narration_args.start_s, "Detik mulai di klip itu");
    auto* narration_unplace =
        narration_cmd->add_subcommand("unplace", "Keluarkan narasi dari rencana edit (rekamannya tetap disimpan)");
    add_project(narration_unplace);
    add_take(narration_unplace);
    narration_unplace->add_option("--format", narration_args.format, "Format video (bawaan: format proyek)");
    auto* narration_filter =
        narration_cmd->add_subcommand("filter", "Proses ulang rekaman dari file aslinya dengan peredam noise lain");
    add_project(narration_filter);
    add_take(narration_filter);
    narration_filter->add_option("filter", narration_args.filter, "afftdn, arnndn, atau tanpa")->required();
    auto* narration_delete =
        narration_cmd->add_subcommand("delete", "Hapus rekaman narasi beserta segmennya di rencana edit");
    add_project(narration_delete);
    add_take(narration_delete);
    for (auto* sub :
         {narration_import, narration_list, narration_place, narration_unplace, narration_filter, narration_delete}) {
        tc::cli::localize(*sub);
    }

    tc::cli::ColorArgs color_args;
    auto* color_cmd = app.add_subcommand(
        "color", "Penyamaan warna antar kamera: profil warna per perangkat dan koreksi ke kamera acuan");
    color_cmd->group("PERINTAH");
    color_cmd->add_option("project", color_args.project, "ID proyek")->required();
    color_cmd->add_option("--acuan", color_args.reference, "Perangkat acuan (bawaan: yang footage-nya paling banyak)");
    color_cmd->add_flag("--nyala", color_args.on, "Pakai koreksi warna saat render (bawaan)");
    color_cmd->add_flag("--mati", color_args.off, "Jangan pakai koreksi warna");
    color_cmd->add_flag("--ukur-ulang", color_args.remeasure, "Ukur ulang dari keyframe");
    color_cmd->add_flag("--json", color_args.json, "Tampilkan dalam format JSON");
    tc::cli::localize(*color_cmd);

    tc::cli::BrandArgs brand_args;
    auto* brand_cmd = app.add_subcommand(
        "brand",
        "Folder brand: logo, intro/outro, latar end screen, dan font berlisensi bebas untuk video & thumbnail");
    brand_cmd->group("PERINTAH");
    brand_cmd->add_flag("--json", brand_args.json, "Tampilkan dalam format JSON");
    tc::cli::localize(*brand_cmd);
    auto* brand_font = brand_cmd->add_subcommand(
        "font", "Tambah font ke brand/fonts. Ditolak tanpa file lisensi bebas (misalnya OFL.txt)");
    brand_font->add_option("file", brand_args.font_file, "File font .ttf atau .otf")
        ->required()
        ->check(CLI::ExistingFile);
    brand_font->add_option("--lisensi", brand_args.license_file, "File lisensi dari unduhan font (OFL.txt)")
        ->required();
    tc::cli::localize(*brand_font);

    tc::cli::AnswerArgs answer_args;
    auto* answer_cmd = app.add_subcommand(
        "answer", "Mode tempel manual: tampilkan paket prompt tugas Claude, simpan jawabannya, atau lewati");
    answer_cmd->group("PERINTAH");
    answer_cmd->add_option("project", answer_args.project, "ID proyek")->required();
    answer_cmd->add_option("task", answer_args.task,
                           "Nama tugas, misalnya story_plan-panduan_keluarga. Kosongkan untuk melihat daftar tugas");
    answer_cmd->add_option("file", answer_args.file,
                           "File berisi seluruh jawaban Claude (teks di luar blok JSON diabaikan); - = dari input");
    answer_cmd->add_flag("--prompt", answer_args.show_prompt, "Tampilkan paket prompt untuk disalin ke chat Claude");
    answer_cmd->add_flag("--lewati", answer_args.skip, "Jangan tanya Claude; tugas ini dikerjakan model lokal");
    answer_cmd->add_flag("--tanya-lagi", answer_args.reopen, "Batalkan --lewati: tanya Claude lagi");
    tc::cli::localize(*answer_cmd);

    tc::cli::ReviewArgs review_args;
    auto* review_cmd = app.add_subcommand(
        "review", "Evaluasi keluarga tiap 3 bulan: ringkasan periode ini, atau simpan jawaban dengan --seru");
    review_cmd->group("PERINTAH");
    review_cmd->add_option("--seru", review_args.fun, "Masih menyenangkan? ya, lumayan, atau tidak");
    review_cmd->add_option("--pertahankan", review_args.keep, "Apa yang mau dipertahankan");
    review_cmd->add_option("--ubah", review_args.change, "Apa yang mau diubah");
    review_cmd->add_option("--catatan", review_args.notes, "Catatan lain (opsional)");
    tc::cli::localize(*review_cmd);

    tc::cli::BackupArgs backup_args;
    auto* backup_cmd = app.add_subcommand(
        "backup", "Salin footage asli ke folder lain dengan checksum SHA-256, atau tampilkan status salinannya");
    backup_cmd->group("PERINTAH");
    backup_cmd->add_option("project", backup_args.project, "ID proyek")->required();
    backup_cmd->add_option(
        "--to", backup_args.to,
        "Folder tujuan, sebaiknya di disk lain (HDD eksternal). Salinan masuk ke <folder>/<proyek>/. "
        "Tanpa --to: hanya tampilkan status");
    backup_cmd->add_flag("--verifikasi", backup_args.verify,
                         "Hitung ulang checksum semua salinan yang tercatat untuk memastikan tidak rusak");
    tc::cli::localize(*backup_cmd);

    tc::cli::WorklogArgs worklog_args;
    std::string steps_help;
    for (const auto& step : tc::work_steps()) {
        steps_help += (steps_help.empty() ? "" : ", ") + step.id;
    }
    auto* worklog_cmd = app.add_subcommand(
        "worklog", "Catat menit kerja manual per langkah, atau tampilkan ringkasan jam kerja proyek");
    worklog_cmd->group("PERINTAH");
    worklog_cmd->add_option("project", worklog_args.project, "ID proyek")->required();
    worklog_cmd->add_option("langkah", worklog_args.step, "Langkah kerja: " + steps_help);
    worklog_cmd->add_option("menit", worklog_args.minutes, "Lama kerja dalam menit");
    worklog_cmd->add_option("--catatan", worklog_args.note, "Catatan singkat (opsional)");
    worklog_cmd->add_option("--tanggal", worklog_args.date, "Tanggal kerja YYYY-MM-DD (bawaan: hari ini)");
    tc::cli::localize(*worklog_cmd);

    tc::cli::CleanArgs clean_args;
    auto* clean_cmd = app.add_subcommand(
        "clean", "Hapus file sementara render, proxy, dan keyframe proyek yang sudah tayang (footage asli aman)");
    clean_cmd->group("PERINTAH");
    clean_cmd->add_option("project", clean_args.project, "ID proyek")->required();
    clean_cmd->add_flag("--ya", clean_args.yes, "Hapus tanpa pertanyaan konfirmasi");
    clean_cmd->add_flag("--paksa", clean_args.force, "Bersihkan juga proyek yang belum berstatus tayang");
    tc::cli::localize(*clean_cmd);

    tc::cli::ArchiveArgs archive_args;
    auto* archive_cmd = app.add_subcommand(
        "archive", "Arsipkan proyek yang sudah tayang: bersihkan file sementara lalu pindahkan ke folder archive/");
    archive_cmd->group("PERINTAH");
    archive_cmd->add_option("project", archive_args.project, "ID proyek")->required();
    archive_cmd->add_flag("--pulihkan", archive_args.restore, "Kembalikan proyek dari arsip ke folder kerja");
    archive_cmd->add_flag("--ya", archive_args.yes, "Arsipkan tanpa pertanyaan konfirmasi");
    archive_cmd->add_flag("--paksa", archive_args.force, "Arsipkan juga proyek yang belum berstatus tayang");
    tc::cli::localize(*archive_cmd);

    tc::cli::PlanEditArgs plan_edit_args;
    auto* plan_edit_cmd = app.add_subcommand(
        "plan-edit",
        "Buka rencana edit (edit_plan.<format>.json) di editor teks ($EDITOR), lalu periksa apakah masih valid");
    plan_edit_cmd->group("PERINTAH");
    plan_edit_cmd->add_option("project", plan_edit_args.project, "ID proyek")->required();
    plan_edit_cmd->add_flag("--cek", plan_edit_args.check_only, "Hanya periksa rencana, tanpa membuka editor");
    plan_edit_cmd->add_option("--format", plan_edit_args.format,
                              "Rencana yang diubah: id format atau output, misalnya shorts-2 (bawaan: format utama)");
    tc::cli::localize(*plan_edit_cmd);

    try {
        app.parse(argc, argv);
    } catch (const CLI::CallForHelp&) {
        std::cout << app.help();
        return kExitOk;
    } catch (const CLI::CallForAllHelp&) {
        std::cout << app.help("", CLI::AppFormatMode::All);
        return kExitOk;
    } catch (const CLI::CallForVersion&) {
        std::cout << "travelcut " << tc::kVersion << "\n";
        return kExitOk;
    } catch (const CLI::ParseError& e) {
        // app.help() above already delegates to the selected subcommand.
        std::cerr << tc::cli::describe_parse_error(e, "travelcut");
        return kExitUsage;
    }

    // Printing the sample brief needs no data folder, so it must not create one.
    if (shot_cmd->parsed() && shot_args.example) {
        std::cout << tc::cli::example_brief_yaml();
        return kExitOk;
    }

    auto paths = prepare_data_dir(data_dir);
    if (!paths) {
        return kExitProblem;
    }
    tc::init_logging(verbose, paths->logs_dir() / "travelcut.log");
    spdlog::debug("travelcut {} dengan folder data {}", tc::kVersion, paths->root().string());

    auto config = tc::load_config(paths->config_file());
    if (!config) {
        print_error(config.error());
        std::cerr << config.error().detail;
        return kExitProblem;
    }

    if (doctor->parsed()) {
        const auto report = doctor_report(*config, *paths);
        if (doctor_json) {
            std::cout << report.to_json().dump(2) << "\n";
        } else {
            std::cout << report.to_text(TC_ISATTY(TC_STDOUT_FD) != 0);
        }
        return report.has_failures() ? kExitProblem : kExitOk;
    }

    if (new_cmd->parsed()) {
        return tc::cli::cmd_new(*paths, new_args);
    }
    if (run_cmd->parsed()) {
        return tc::cli::cmd_run(*paths, *config, run_args, verbose);
    }
    if (clock_cmd->parsed()) {
        return tc::cli::cmd_clock(*paths, clock_args);
    }
    if (render_cmd->parsed()) {
        return tc::cli::cmd_render(*paths, *config, render_args, verbose);
    }
    if (shot_cmd->parsed()) {
        return tc::cli::cmd_shotlist(*paths, *config, shot_args, verbose);
    }
    if (gaps_cmd->parsed()) {
        return tc::cli::cmd_gaps(*paths, *config, gaps_args, verbose);
    }
    if (check_cmd->parsed()) {
        return tc::cli::cmd_check(*paths, *config, check_args, verbose);
    }
    if (status_cmd->parsed()) {
        return tc::cli::cmd_status(*paths, status_project, status_value, status_date);
    }
    if (schedule_cmd->parsed()) {
        return tc::cli::cmd_schedule(*paths, schedule_args);
    }
    if (calendar_cmd->parsed()) {
        return tc::cli::cmd_calendar(*paths, *config, calendar_args);
    }
    if (music_cmd->parsed()) {
        for (auto* sub : music_cmd->get_subcommands()) {
            music_args.action = sub->get_name();
        }
        return tc::cli::cmd_music(*paths, *config, music_args, verbose);
    }
    if (narration_cmd->parsed()) {
        for (auto* sub : narration_cmd->get_subcommands()) {
            narration_args.action = sub->get_name();
        }
        return tc::cli::cmd_narration(*paths, *config, narration_args);
    }
    if (color_cmd->parsed()) {
        return tc::cli::cmd_color(*paths, color_args);
    }
    if (brand_cmd->parsed()) {
        if (brand_font->parsed()) {
            brand_args.action = "font";
        }
        return tc::cli::cmd_brand(*paths, brand_args);
    }
    if (answer_cmd->parsed()) {
        return tc::cli::cmd_answer(*paths, answer_args);
    }
    if (review_cmd->parsed()) {
        return tc::cli::cmd_review(*paths, *config, review_args);
    }
    if (backup_cmd->parsed()) {
        return tc::cli::cmd_backup(*paths, backup_args);
    }
    if (worklog_cmd->parsed()) {
        return tc::cli::cmd_worklog(*paths, worklog_args);
    }
    if (clean_cmd->parsed()) {
        return tc::cli::cmd_clean(*paths, clean_args);
    }
    if (archive_cmd->parsed()) {
        return tc::cli::cmd_archive(*paths, archive_args);
    }
    if (plan_edit_cmd->parsed()) {
        return tc::cli::cmd_plan_edit(*paths, plan_edit_args);
    }

    if (diagnose->parsed()) {
        const std::optional<std::string> project =
            diagnose_project.empty() ? std::nullopt : std::optional<std::string>(diagnose_project);
        const auto report = doctor_report(*config, *paths);
        const auto rules = tc::RedactionRules::for_paths(*paths, home_dir());
        auto summary = tc::create_diagnostic_bundle(*paths, project, report, rules, fs::absolute(diagnose_out));
        if (!summary) {
            print_error(summary.error());
            return kExitProblem;
        }
        std::cout << "Paket diagnosis dibuat: " << summary->output.string() << "\nIsi (" << summary->entries.size()
                  << " file):\n";
        for (const auto& entry : summary->entries) {
            std::cout << "  - " << entry << "\n";
        }
        std::cout << "Periksa isinya dulu sebelum dikirim ke orang lain.\n";
        return kExitOk;
    }

    return kExitOk;
}
