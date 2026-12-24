#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Embedded.hpp"
#include "core/Glossary.hpp"
#include "core/Yaml.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

// Fictional family and places.
Glossary sample() {
    Glossary g;
    g.family = {{"Rara", "Kakak", {"Kak Rara"}}, {"Bagaskara", "Adik", {}}, {"Budi", "Ayah", {}}};
    g.places = {"Pantai Contohsari", "Parangtritis", "Bukit Kabut Biru"};
    g.terms = {"snorkeling"};
    g.corrections = {{"bakso bakar ny", "bakso bakar"}, {"sun rise", "sunrise"}};
    return g;
}

std::vector<models::Word> words(std::initializer_list<const char*> texts) {
    std::vector<models::Word> out;
    double t = 0.0;
    for (const auto* text : texts) {
        out.push_back(models::Word{t, t + 0.5, text, 0.8});
        t += 0.5;
    }
    return out;
}

}  // namespace

TEST_CASE("glossary file: missing, empty, valid, invalid", "[glossary]") {
    test::TempDir dir;
    auto missing = load_glossary(dir.path() / "glossary.yaml");
    REQUIRE(missing.has_value());
    CHECK(missing->family.empty());

    test::write_file(dir.path() / "kosong.yaml", "");
    CHECK(load_glossary(dir.path() / "kosong.yaml").has_value());

    test::write_file(dir.path() / "g.yaml", R"(
family:
  - name: Rara
    role: Kakak
    aliases: [Kak Rara]
  - name: Budi
places: [Pantai Contohsari]
terms: [snorkeling]
corrections:
  sun rise: sunrise
)");
    auto g = load_glossary(dir.path() / "g.yaml");
    REQUIRE(g.has_value());
    CHECK(g->schema_version == 1);
    CHECK(g->family.size() == 2);
    CHECK(g->family[1].role == "Anggota");
    CHECK(g->corrections.at("sun rise") == "sunrise");

    test::write_file(dir.path() / "salah.yaml", "family:\n  - nama: Rara\n");
    auto bad = load_glossary(dir.path() / "salah.yaml");
    REQUIRE_FALSE(bad);
    CHECK_THAT(bad.error().message, ContainsSubstring("glossary.yaml"));
}

TEST_CASE("the default glossary template is valid", "[glossary]") {
    const auto text = find_embedded(embedded::defaults_files(), "data/glossary.yaml");
    REQUIRE(text.has_value());
    test::TempDir dir;
    test::write_file(dir.path() / "glossary.yaml", std::string(*text));
    auto g = load_glossary(dir.path() / "glossary.yaml");
    REQUIRE(g.has_value());
    CHECK(g->family.empty());
}

TEST_CASE("whisper initial prompt lists names, places and terms", "[glossary]") {
    const auto prompt = glossary_prompt(sample());
    CHECK(prompt ==
          "Nama: Rara, Kak Rara, Bagaskara, Budi. Tempat: Pantai Contohsari, Parangtritis, Bukit Kabut Biru. "
          "Istilah: snorkeling, bakso bakar, sunrise.");
    CHECK(glossary_prompt(Glossary{}).empty());
    const auto short_prompt = glossary_prompt(sample(), 30);
    CHECK(short_prompt.size() <= 30);
    CHECK(short_prompt == "Nama: Rara, Kak Rara,");
}

TEST_CASE("edit distance", "[glossary]") {
    CHECK(edit_distance("parangtritis", "parangtritis", 2) == 0);
    CHECK(edit_distance("parangtritis", "parangtritiz", 2) == 1);
    CHECK(edit_distance("kitten", "sitting", 5) == 3);
    CHECK(edit_distance("abc", "abcdefgh", 2) == 3);  // capped
    CHECK(normalize_word("\"Parangtritis!\"") == "parangtritis");
    CHECK(normalize_word("...") == "");
}

TEST_CASE("transcript corrections", "[glossary]") {
    const TranscriptCorrector fix(sample());
    SECTION("capitalisation and punctuation are kept around the name") {
        CHECK(fix.correct_text("ayo rara, cepat!") == "ayo Rara, cepat!");
        CHECK(fix.correct_text("kita ke parangtritis.") == "kita ke Parangtritis.");
    }
    SECTION("split, joined and slightly misheard names") {
        CHECK(fix.correct_text("pantai parang tritis") == "pantai Parangtritis");
        CHECK(fix.correct_text("di pantai contoh sari") == "di Pantai Contohsari");
        CHECK(fix.correct_text("ke parangtritiz") == "ke Parangtritis");
        CHECK(fix.correct_text("bukit kabut biruu") == "Bukit Kabut Biru");
        CHECK(fix.correct_text("main snorkling yuk") == "main snorkeling yuk");
        CHECK(fix.correct_text("halo kak rara") == "halo Kak Rara");
    }
    SECTION("explicit corrections win and match whole words only") {
        CHECK(fix.correct_text("lihat sun rise") == "lihat sunrise");
        CHECK(fix.correct_text("Bakso bakar ny enak") == "bakso bakar enak");
        CHECK(fix.correct_text("sunrisenya") == "sunrisenya");
    }
    SECTION("short names are never fuzzy-matched, ordinary words stay") {
        CHECK(fix.correct_text("budi bagus sekali") == "Budi bagus sekali");
        CHECK(fix.correct_text("rasa enak") == "rasa enak");
        CHECK(fix.correct_text("") == "");
    }
}

TEST_CASE("corrected words keep timestamps; merged words span both", "[glossary]") {
    const TranscriptCorrector fix(sample());
    const auto out = fix.correct_words(words({"ke", "parang", "tritis,", "rara"}));
    REQUIRE(out.size() == 3);
    CHECK(out[1].text == "Parangtritis,");
    CHECK(out[1].start_s == Approx(0.5));
    CHECK(out[1].end_s == Approx(1.5));
    CHECK(out[2].text == "Rara");
    CHECK(out[2].start_s == Approx(1.5));

    std::vector<models::TranscriptSegment> segments(2);
    segments[0].words = words({"di", "parang", "tritis"});
    segments[0].text = "di parang tritis";
    segments[1].text = "halo bagaskara";  // without word timestamps
    fix.correct(segments);
    CHECK(segments[0].text == "di Parangtritis");
    CHECK(segments[0].words.size() == 2);
    CHECK(segments[1].text == "halo Bagaskara");
}
