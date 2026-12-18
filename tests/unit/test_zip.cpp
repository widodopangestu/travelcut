#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "core/Zip.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

namespace {

std::uint32_t read32(const std::string& s, std::size_t at) {
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; --i) {
        v = (v << 8U) | static_cast<unsigned char>(s.at(at + static_cast<std::size_t>(i)));
    }
    return v;
}

std::uint16_t read16(const std::string& s, std::size_t at) {
    return static_cast<std::uint16_t>(static_cast<unsigned char>(s.at(at)) |
                                      (static_cast<unsigned char>(s.at(at + 1)) << 8U));
}

}  // namespace

TEST_CASE("crc32 matches the standard check value", "[zip]") {
    CHECK(crc32("123456789") == 0xCBF43926U);
    CHECK(crc32("") == 0U);
}

TEST_CASE("zip archive structure", "[zip]") {
    ZipWriter zip;
    zip.add("a.txt", "halo");
    zip.add("dir/b.json", "{}");
    CHECK(zip.size() == 2);
    const std::string bytes = zip.bytes();

    CHECK(read32(bytes, 0) == 0x04034b50U);
    CHECK(read32(bytes, 14) == crc32("halo"));
    CHECK(read32(bytes, 18) == 4);
    CHECK(read16(bytes, 26) == 5);
    CHECK(bytes.substr(30, 5) == "a.txt");
    CHECK(bytes.substr(35, 4) == "halo");

    const std::size_t end = bytes.size() - 22;
    CHECK(read32(bytes, end) == 0x06054b50U);
    CHECK(read16(bytes, end + 10) == 2);
    const std::uint32_t central = read32(bytes, end + 16);
    CHECK(read32(bytes, central) == 0x02014b50U);
    // second local header offset recorded in the second central entry
    const std::size_t second_central = central + 46 + 5;
    CHECK(read32(bytes, second_central) == 0x02014b50U);
    const std::uint32_t second_offset = read32(bytes, second_central + 42);
    CHECK(read32(bytes, second_offset) == 0x04034b50U);
}

TEST_CASE("zip is written to disk", "[zip]") {
    test::TempDir dir;
    ZipWriter zip;
    zip.add("x", "y");
    REQUIRE(zip.write(dir.path() / "out.zip").has_value());
    CHECK(test::read_file(dir.path() / "out.zip") == zip.bytes());
}
