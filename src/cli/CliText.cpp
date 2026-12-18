#include "cli/CliText.hpp"

#include <map>

namespace tc::cli {

void localize(CLI::App& app) {
    auto formatter = app.get_formatter();
    formatter->label("Usage", "Cara pakai");
    formatter->label("OPTIONS", "OPSI");
    formatter->label("POSITIONALS", "ARGUMEN");
    formatter->label("SUBCOMMANDS", "PERINTAH");
    formatter->label("SUBCOMMAND", "PERINTAH");
    formatter->label("REQUIRED", "WAJIB");
    formatter->label("TEXT", "TEKS");
    formatter->label("INT", "ANGKA");
    formatter->label("FLOAT", "ANGKA");
    formatter->label("Env", "Variabel lingkungan");
    formatter->label("Excludes", "Tidak bisa bersama");
    formatter->label("Needs", "Membutuhkan");
    app.option_defaults()->group("OPSI");
    app.set_help_flag("-h,--help", "Tampilkan bantuan ini lalu keluar");
}

std::string describe_parse_error(const CLI::Error& error, const std::string& program) {
    static const std::map<std::string, std::string> messages = {
        {"RequiredError", "Ada argumen atau opsi wajib yang belum diisi"},
        {"ExtrasError", "Ada argumen yang tidak dikenal"},
        {"ArgumentMismatch", "Jumlah nilai untuk sebuah opsi tidak sesuai"},
        {"ConversionError", "Nilai sebuah opsi tidak bisa dibaca"},
        {"ValidationError", "Nilai sebuah opsi tidak valid"},
        {"ExcludesError", "Dua opsi ini tidak boleh dipakai bersamaan"},
        {"RequiresError", "Opsi ini membutuhkan opsi lain"},
        {"OptionNotFound", "Opsi tidak dikenal"},
    };
    const auto it = messages.find(error.get_name());
    const std::string summary = it != messages.end() ? it->second : "Perintah tidak bisa dibaca";
    return "Kesalahan: " + summary + " (" + error.what() + ").\nJalankan \"" + program +
           " --help\" untuk melihat cara pakai.\n";
}

}  // namespace tc::cli
