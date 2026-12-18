#include <catch2/catch_test_macros.hpp>

#include "core/Sha256.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

TEST_CASE("SHA-256 matches the FIPS 180-4 test vectors", "[sha256]") {
    CHECK(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256_hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("SHA-256 gives the same digest however the data is split", "[sha256]") {
    std::string data;
    for (int i = 0; i < 5000; ++i) {
        data += static_cast<char>(i * 31);
    }
    for (const std::size_t piece : {1U, 7U, 63U, 64U, 65U, 1000U}) {
        Sha256 s;
        for (std::size_t at = 0; at < data.size(); at += piece) {
            s.update(std::string_view(data).substr(at, piece));
        }
        CHECK(s.hex() == sha256_hex(data));
    }
}

TEST_CASE("SHA-256 of a file", "[sha256]") {
    test::TempDir dir;
    test::write_file(dir.path() / "a.bin", "abc");
    auto h = sha256_file(dir.path() / "a.bin");
    REQUIRE(h.has_value());
    CHECK(*h == sha256_hex("abc"));
    CHECK_FALSE(sha256_file(dir.path() / "tidak-ada").has_value());
}
