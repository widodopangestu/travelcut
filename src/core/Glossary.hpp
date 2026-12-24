#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Models.hpp"

namespace tc {

// data/glossary.yaml: names, places and local terms the speech recogniser does not know.
struct GlossaryPerson {
    std::string name;
    std::string role{"Anggota"};       // used instead of the name when anonymising (Phase 12)
    std::vector<std::string> aliases;  // other ways the person is called, e.g. "Kak Rara"
};
TC_DEFINE_JSON(GlossaryPerson, name, role, aliases)

struct Glossary {
    int schema_version{1};
    std::vector<GlossaryPerson> family;
    std::vector<std::string> places;
    std::vector<std::string> terms;
    std::map<std::string, std::string> corrections;  // wrong spelling -> right spelling
};
TC_DEFINE_JSON(Glossary, schema_version, family, places, terms, corrections)

inline constexpr int kGlossaryVersion = 1;

// Loads and validates data/glossary.yaml. A missing file is an empty glossary.
Result<Glossary> load_glossary(const std::filesystem::path& file);

// Short hint text for whisper.cpp's initial prompt, listing names, places and terms so the
// recogniser spells them right. Truncated at a word boundary to `max_chars`.
std::string glossary_prompt(const Glossary& glossary, std::size_t max_chars = 600);

// Fixes recognised text with the glossary:
//  1. explicit `corrections` (case-insensitive, whole words);
//  2. names, aliases, places and terms written differently: other capitalisation, split or
//     joined words ("parang tritis" -> "Parangtritis"), or one typo in words of 5+ letters
//     (two typos from 9 letters).
// Words keep their timestamps; merged words span the time of the words they replace.
class TranscriptCorrector {
public:
    explicit TranscriptCorrector(const Glossary& glossary);

    [[nodiscard]] std::vector<models::Word> correct_words(const std::vector<models::Word>& words) const;
    [[nodiscard]] std::string correct_text(const std::string& text) const;
    // Corrects words and rebuilds each segment's text from them.
    void correct(std::vector<models::TranscriptSegment>& segments) const;

private:
    struct Entry {
        std::vector<std::string> key;  // normalised words to match
        std::string replacement;
        bool fuzzy{false};
    };
    std::vector<Entry> entries_;  // longest phrases first
};

// Lower-case, without punctuation at either end (used to compare words).
std::string normalize_word(std::string_view word);

// Classic edit distance on bytes, capped: returns limit + 1 once it is exceeded.
std::size_t edit_distance(std::string_view a, std::string_view b, std::size_t limit);

}  // namespace tc
