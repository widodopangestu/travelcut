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
