#include <catch2/catch_test_macros.hpp>

#include "core/Redact.hpp"
#include "support/TestSupport.hpp"

using namespace tc;

TEST_CASE("redaction replaces paths, family names and e-mails", "[redact]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data");
    test::write_file(paths.glossary_file(), R"(
family:
  - name: Budi Santoso
    role: Ayah
  - name: Budi
    role: Ayah
  - name: Sari
  - role: TanpaNama
places: [Pantai Contoh]
)");
    const auto rules = RedactionRules::for_paths(paths, "/home/keluarga");
    const std::string text = "Folder " + paths.root().string() +
                             "/work, rumah /home/keluarga/Videos, "
                             "Budi Santoso dan Sari, email budi@contoh.id";
    const std::string out = redact(text, rules);
    CHECK(out == "Folder <DATA>/work, rumah ~/Videos, <Ayah> dan <Anggota>, email <email>");
}

TEST_CASE("redaction works without a glossary or home", "[redact]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    const auto rules = RedactionRules::for_paths(paths, {});
    CHECK(redact("tidak ada yang rahasia", rules) == "tidak ada yang rahasia");
}

TEST_CASE("a broken glossary is ignored", "[redact]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    test::write_file(paths.glossary_file(), "family: [rusak\n");
    CHECK(RedactionRules::for_paths(paths, {}).replacements.size() == 1);
    test::write_file(paths.glossary_file(), "family: bukan-daftar\n");
    CHECK(RedactionRules::for_paths(paths, {}).replacements.size() == 1);
}

TEST_CASE("empty replacement keys are ignored", "[redact]") {
    RedactionRules rules;
    rules.replacements = {{"", "x"}, {"a", "b"}};
    CHECK(redact("aa", rules) == "bb");
}
