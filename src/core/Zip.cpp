#include "core/Zip.hpp"

#include <array>

#include "core/JsonFile.hpp"

namespace tc {

namespace {

constexpr std::uint32_t kCrcPolynomial = 0xEDB88320U;
constexpr std::uint32_t kLocalHeaderSignature = 0x04034b50U;
constexpr std::uint32_t kCentralHeaderSignature = 0x02014b50U;
constexpr std::uint32_t kEndSignature = 0x06054b50U;
constexpr std::uint16_t kVersion = 20;
constexpr std::uint16_t kUtf8Flag = 0x0800;
// 2026-01-01 00:00 in MS-DOS format; a fixed time keeps bundles reproducible.
constexpr std::uint16_t kDosTime = 0;
constexpr std::uint16_t kDosDate = ((2026 - 1980) << 9) | (1 << 5) | 1;

std::array<std::uint32_t, 256> make_crc_table() {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < table.size(); ++i) {
        std::uint32_t c = i;
        for (int k = 0; k < 8; ++k) {  // NOLINT(readability-magic-numbers)
            c = (c & 1U) != 0 ? kCrcPolynomial ^ (c >> 1U) : c >> 1U;
        }
        table.at(i) = c;
    }
    return table;
}

void put16(std::string& out, std::uint16_t v) {
    out.push_back(static_cast<char>(v & 0xFFU));
    out.push_back(static_cast<char>((v >> 8U) & 0xFFU));
}

void put32(std::string& out, std::uint32_t v) {
    put16(out, static_cast<std::uint16_t>(v & 0xFFFFU));
    put16(out, static_cast<std::uint16_t>(v >> 16U));
}

}  // namespace

std::uint32_t crc32(std::string_view data) {
    static const auto table = make_crc_table();
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char ch : data) {
        crc = table.at((crc ^ static_cast<unsigned char>(ch)) & 0xFFU) ^ (crc >> 8U);
    }
    return crc ^ 0xFFFFFFFFU;
}

void ZipWriter::add(std::string name, std::string content) {
    entries_.push_back(Entry{std::move(name), std::move(content)});
}

std::string ZipWriter::bytes() const {
    std::string out;
    std::string central;
    for (const auto& entry : entries_) {
        const auto offset = static_cast<std::uint32_t>(out.size());
        const std::uint32_t crc = crc32(entry.content);
        const auto size = static_cast<std::uint32_t>(entry.content.size());
        const auto name_len = static_cast<std::uint16_t>(entry.name.size());

        put32(out, kLocalHeaderSignature);
        put16(out, kVersion);
        put16(out, kUtf8Flag);
        put16(out, 0);  // stored
        put16(out, kDosTime);
        put16(out, kDosDate);
        put32(out, crc);
        put32(out, size);
        put32(out, size);
        put16(out, name_len);
        put16(out, 0);  // extra length
        out += entry.name;
        out += entry.content;

        put32(central, kCentralHeaderSignature);
        put16(central, kVersion);  // made by
        put16(central, kVersion);  // needed
        put16(central, kUtf8Flag);
        put16(central, 0);
        put16(central, kDosTime);
        put16(central, kDosDate);
        put32(central, crc);
        put32(central, size);
        put32(central, size);
        put16(central, name_len);
        put16(central, 0);  // extra
        put16(central, 0);  // comment
        put16(central, 0);  // disk
        put16(central, 0);  // internal attributes
        put32(central, 0);  // external attributes
        put32(central, offset);
        central += entry.name;
    }
    const auto central_offset = static_cast<std::uint32_t>(out.size());
    out += central;
    put32(out, kEndSignature);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<std::uint16_t>(entries_.size()));
    put16(out, static_cast<std::uint16_t>(entries_.size()));
    put32(out, static_cast<std::uint32_t>(central.size()));
    put32(out, central_offset);
    put16(out, 0);  // comment length
    return out;
}

Result<void> ZipWriter::write(const std::filesystem::path& path) const {
    return write_text_file_atomic(path, bytes());
}

}  // namespace tc
