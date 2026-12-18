// travelcut-server: REST API, WebSocket progress and the web GUI in one program.

#include <charconv>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include <CLI/CLI.hpp>

#include "cli/CliText.hpp"
#include "core/Config.hpp"
#include "core/Logging.hpp"
#include "core/Paths.hpp"
#include "core/Version.hpp"
#include "server/Server.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    CLI::App app{
        "travelcut-server: menjalankan TravelCut sebagai server web. Buka GUI di browser\n"
        "(http://localhost:8080), atau dari HP di Wi-Fi yang sama dengan mode LAN.\n"
        "Panduan: docs/panduan/07a-server.md.",
        "travelcut-server"};
    tc::cli::localize(app);
    app.set_version_flag("--version", std::string("travelcut-server ") + tc::kVersion,
                         "Tampilkan versi program lalu keluar");

    std::string data_dir;
    int port = 0;
    bool lan = false;
    bool local_only = false;
    bool renew_token = false;
    std::string web_dir;
    bool verbose = false;
    app.add_option("--data-dir", data_dir,
                   "Lokasi folder data pengguna. Bawaan: ~/.local/share/travelcut (Linux), %APPDATA%\\TravelCut "
                   "(Windows). Bisa juga diatur lewat variabel TRAVELCUT_DATA_DIR");
    app.add_option("-p,--port", port, "Port server. Bawaan: server.port di config.yaml (8080)")
        ->check(CLI::Validator(
            [](const std::string& value) -> std::string {
                int number = 0;
                const std::string_view text(value);
                const auto [end, ec] =
                    std::from_chars(text.data(), text.data() + text.size(),
                                    number);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
                const bool ok = ec == std::errc{} && end == text.end() && number >= 1 &&
                                number <= 65535;  // NOLINT(readability-magic-numbers)
                return ok ? std::string{} : "Port harus angka 1 sampai 65535, misalnya 8080";
            },
            ""))
        ->type_name("ANGKA");
    auto* lan_flag = app.add_flag("--lan", lan,
                                  "Mode LAN: bisa dibuka dari HP di Wi-Fi yang sama, wajib HTTPS dan token. "
                                  "Bawaan: server.lan di config.yaml");
    app.add_flag("--lokal", local_only, "Hanya komputer ini (127.0.0.1), walaupun server.lan di config.yaml aktif")
        ->excludes(lan_flag);
    app.add_flag("--token-baru", renew_token,
                 "Buat token baru untuk mode LAN; tautan dan HP yang memakai token lama harus dibuka ulang");
    app.add_option("--web-dir", web_dir, "Folder hasil build frontend (web/dist) jika tidak di-embed ke program")
        ->check(CLI::Validator(
            [](const std::string& value) -> std::string {
                std::error_code ec;
                return std::filesystem::is_directory(value, ec)
                           ? std::string{}
                           : "Folder " + value + " tidak ditemukan. Jalankan npm run build di folder web/ dulu";
            },
            ""))
        ->type_name("FOLDER");
    app.add_flag("-v,--verbose", verbose, "Tampilkan detail proses dan log server");

    try {
        app.parse(argc, argv);
    } catch (const CLI::CallForHelp&) {
        std::cout << app.help();
        return 0;
    } catch (const CLI::CallForVersion&) {
        std::cout << "travelcut-server " << tc::kVersion << "\n";
        return 0;
    } catch (const CLI::ParseError& e) {
        std::cerr << tc::cli::describe_parse_error(e, "travelcut-server");
        return 2;
    }

    const std::optional<fs::path> override = data_dir.empty() ? std::nullopt : std::optional<fs::path>(data_dir);
    auto root = tc::resolve_data_dir(override, tc::current_platform(), tc::system_env());
    if (!root) {
        std::cerr << "Kesalahan: " << root.error().message << "\n";
        return 1;
    }
    const tc::Paths paths(*root);
    if (auto layout = paths.ensure_layout(); !layout) {
        std::cerr << "Kesalahan: " << layout.error().message << "\n";
        return 1;
    }
    if (auto copied = paths.install_defaults(tc::embedded::defaults_files()); !copied) {
        std::cerr << "Kesalahan: " << copied.error().message << "\n";
        return 1;
    }
    tc::init_logging(verbose, paths.logs_dir() / "travelcut-server.log");
    auto config = tc::load_config(paths.config_file());
    if (!config) {
        std::cerr << "Kesalahan: " << config.error().message << "\n";
        if (!config.error().detail.empty()) {
            std::cerr << config.error().detail;
        }
        return 1;
    }

    tc::server::ServerOptions options;
    if (port > 0) {
        options.port = port;
    }
    if (lan) {
        options.lan = true;
    } else if (local_only) {
        options.lan = false;
    }
    options.renew_token = renew_token;
    if (!web_dir.empty()) {
        options.web_dir = fs::absolute(web_dir);
    }
    options.verbose = verbose;
    return tc::server::run_server(paths, *config, options);
}
