#include "core/JsonFile.hpp"

#include <fstream>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace tc {

Result<std::string> read_text_file(const fs::path& path) {
    const std::ifstream in(path, std::ios::binary);
    if (!in) {
        return make_error(ErrorCode::NotFound, "File " + path.string() + " tidak ditemukan atau tidak bisa dibaca.");
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

Result<void> write_text_file_atomic(const fs::path& path, std::string_view text) {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
    }
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) {
            fs::remove(tmp, ec);
            return make_error(ErrorCode::Io,
                              "File " + path.string() + " tidak bisa disimpan. Periksa izin folder dan ruang disk.");
        }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        return make_error(ErrorCode::Io,
                          "File " + path.string() + " tidak bisa disimpan. Periksa izin folder dan ruang disk.",
                          ec.message());
    }
    return {};
}

Result<nlohmann::json> read_json_file(const fs::path& path) {
    auto text = read_text_file(path);
    if (!text) {
        return tl::unexpected(text.error());
    }
    auto parsed = nlohmann::json::parse(*text, nullptr, /*allow_exceptions=*/false);
    if (parsed.is_discarded()) {
        return make_error(ErrorCode::Parse,
                          "File " + path.string() +
                              " rusak (bukan JSON yang valid). Pulihkan dari backup atau jalankan ulang tahap "
                              "yang membuatnya.");
    }
    return parsed;
}

Result<void> write_json_file_atomic(const fs::path& path, const nlohmann::json& value) {
    constexpr int kIndent = 2;
    return write_text_file_atomic(path, value.dump(kIndent) + "\n");
}

}  // namespace tc
