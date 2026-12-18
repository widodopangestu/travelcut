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
                   "(Windows). Bisa juga diatur lewat variabel TRAVELCUT_DATA_DIR");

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
                           "Format video yang dirender (bawaan: format proyek). Harus sudah ada rencana editnya");
    render_cmd->add_flag("--subtitle", render_args.subtitles,
                         "Bakar subtitle ke dalam video (bawaan: hanya file .srt di samping video)");
    tc::cli::localize(*render_cmd);

    tc::cli::PlanEditArgs plan_edit_args;
    auto* plan_edit_cmd = app.add_subcommand(
        "plan-edit",
        "Buka rencana edit (edit_plan.<format>.json) di editor teks ($EDITOR), lalu periksa apakah masih valid");
    plan_edit_cmd->group("PERINTAH");
    plan_edit_cmd->add_option("project", plan_edit_args.project, "ID proyek")->required();
    plan_edit_cmd->add_flag("--cek", plan_edit_args.check_only, "Hanya periksa rencana, tanpa membuka editor");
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
