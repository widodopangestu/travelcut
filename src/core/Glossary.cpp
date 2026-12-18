#include "core/Glossary.hpp"

#include <algorithm>
#include <cctype>
#include <numeric>
#include <set>
#include <sstream>
#include <system_error>

#include "core/JsonFile.hpp"
#include "core/Schema.hpp"
#include "core/Yaml.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::size_t kMaxSpan = 3;
constexpr std::size_t kFuzzyMinLength = 6;
constexpr std::size_t kFuzzyTwoTyposLength = 9;

bool is_word_char(unsigned char c) {
    return std::isalnum(c) != 0 || c >= 0x80;  // NOLINT(readability-magic-numbers) keep UTF-8 letters
}

std::vector<std::string> split_words(std::string_view text) {
    std::vector<std::string> words;
    std::istringstream in{std::string(text)};
    for (std::string w; in >> w;) {
        words.push_back(w);
    }
    return words;
}

std::string join_words(const std::vector<models::Word>& words) {
    std::string text;
    for (const auto& w : words) {
        if (!text.empty()) {
            text += ' ';
        }
        text += w.text;
    }
    return text;
}

std::vector<std::string> normalized_words(std::string_view phrase) {
    std::vector<std::string> out;
    for (const auto& w : split_words(phrase)) {
        if (auto n = normalize_word(w); !n.empty()) {
            out.push_back(std::move(n));
        }
    }
    return out;
}

std::string concat(const std::vector<std::string>& words) {
    return std::accumulate(words.begin(), words.end(), std::string{});
}

std::string leading_punct(std::string_view word) {
    std::size_t i = 0;
    while (i < word.size() && !is_word_char(static_cast<unsigned char>(word[i]))) {
        ++i;
    }
    return std::string(word.substr(0, i));
}

std::string trailing_punct(std::string_view word) {
    std::size_t i = word.size();
    while (i > 0 && !is_word_char(static_cast<unsigned char>(word[i - 1]))) {
        --i;
    }
    return std::string(word.substr(i));
}

}  // namespace

std::string normalize_word(std::string_view word) {
    std::size_t begin = 0;
    std::size_t end = word.size();
    while (begin < end && !is_word_char(static_cast<unsigned char>(word[begin]))) {
        ++begin;
    }
    while (end > begin && !is_word_char(static_cast<unsigned char>(word[end - 1]))) {
        --end;
    }
    std::string out(word.substr(begin, end - begin));
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::size_t edit_distance(std::string_view a, std::string_view b, std::size_t limit) {
    const std::size_t diff = a.size() > b.size() ? a.size() - b.size() : b.size() - a.size();
    if (diff > limit) {
        return limit + 1;
    }
    std::vector<std::size_t> prev(b.size() + 1);
    std::vector<std::size_t> cur(b.size() + 1);
    std::iota(prev.begin(), prev.end(), std::size_t{0});
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        std::size_t row_min = cur[0];
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t cost = a[i - 1] == b[j - 1] ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
            row_min = std::min(row_min, cur[j]);
        }
        if (row_min > limit) {
            return limit + 1;
        }
        std::swap(prev, cur);
    }
    return std::min(prev[b.size()], limit + 1);
}

Result<Glossary> load_glossary(const fs::path& file) {
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        return Glossary{};
    }
    auto text = read_text_file(file);
    if (!text) {
        return tl::unexpected(text.error());
    }
    auto doc = yaml_to_json(*text, "glossary.yaml");
    if (!doc) {
        return tl::unexpected(doc.error());
    }
    if (doc->is_null()) {
        return Glossary{};  // empty file
    }
    if (doc->is_object() && !doc->contains("schema_version")) {
        (*doc)["schema_version"] = kGlossaryVersion;
    }
    if (auto valid = SchemaRegistry::builtin().validate("glossary", *doc, "data/glossary.yaml"); !valid) {
        return tl::unexpected(valid.error());
    }
    return doc->get<Glossary>();
}

std::string glossary_prompt(const Glossary& glossary, std::size_t max_chars) {
    std::vector<std::string> names;
    for (const auto& person : glossary.family) {
        names.push_back(person.name);
        names.insert(names.end(), person.aliases.begin(), person.aliases.end());
    }
    std::vector<std::string> terms = glossary.terms;
    for (const auto& [wrong, right] : glossary.corrections) {
        terms.push_back(right);
    }
    const auto list = [](const std::vector<std::string>& items) {
        std::string out;
        std::set<std::string> seen;
        for (const auto& item : items) {
            if (item.empty() || !seen.insert(item).second) {
                continue;
            }
            out += (out.empty() ? "" : ", ") + item;
        }
        return out;
    };
    std::string prompt;
    const auto add = [&](const char* label, const std::vector<std::string>& items) {
        if (auto text = list(items); !text.empty()) {
            prompt += (prompt.empty() ? "" : " ") + std::string(label) + ": " + text + ".";
        }
    };
    add("Nama", names);
    add("Tempat", glossary.places);
    add("Istilah", terms);
    if (prompt.size() > max_chars) {
        auto cut = prompt.rfind(' ', max_chars);
        prompt.resize(cut == std::string::npos ? max_chars : cut);
    }
    return prompt;
}

TranscriptCorrector::TranscriptCorrector(const Glossary& glossary) {
    for (const auto& [wrong, right] : glossary.corrections) {
        if (auto key = normalized_words(wrong); !key.empty() && !right.empty()) {
            entries_.push_back(Entry{std::move(key), right, false});
        }
    }
    std::vector<std::string> canonical;
    for (const auto& person : glossary.family) {
        canonical.push_back(person.name);
        canonical.insert(canonical.end(), person.aliases.begin(), person.aliases.end());
    }
    canonical.insert(canonical.end(), glossary.places.begin(), glossary.places.end());
    canonical.insert(canonical.end(), glossary.terms.begin(), glossary.terms.end());
    for (const auto& term : canonical) {
        if (auto key = normalized_words(term); !key.empty()) {
            entries_.push_back(Entry{std::move(key), term, true});
        }
    }
    // Explicit corrections first, then longer phrases before shorter ones.
    std::ranges::stable_sort(entries_, [](const Entry& a, const Entry& b) {
        if (a.fuzzy != b.fuzzy) {
            return !a.fuzzy;
        }
        return concat(a.key).size() > concat(b.key).size();
    });
}

std::vector<models::Word> TranscriptCorrector::correct_words(const std::vector<models::Word>& words) const {
    std::vector<models::Word> out;
    std::vector<std::string> norm;
    norm.reserve(words.size());
    for (const auto& w : words) {
        norm.push_back(normalize_word(w.text));
    }
    std::size_t i = 0;
    while (i < words.size()) {
        bool replaced = false;
        for (std::size_t len = std::min(kMaxSpan, words.size() - i); len >= 1 && !replaced; --len) {
            const std::vector<std::string> span(norm.begin() + static_cast<std::ptrdiff_t>(i),
                                                norm.begin() + static_cast<std::ptrdiff_t>(i + len));
            if (std::ranges::any_of(span, [](const std::string& s) { return s.empty(); })) {
                continue;
            }
            const std::string joined = concat(span);
            for (const auto& entry : entries_) {
                const std::string key_joined = concat(entry.key);
                bool match = (span == entry.key) || joined == key_joined;
                // Typos only within the same number of words, so a neighbouring word is never absorbed.
                if (!match && entry.fuzzy && key_joined.size() >= kFuzzyMinLength && len == entry.key.size()) {
                    const std::size_t limit = key_joined.size() >= kFuzzyTwoTyposLength ? 2 : 1;
                    match = edit_distance(joined, key_joined, limit) <= limit;
                }
                if (!match) {
                    continue;
                }
                models::Word merged;
                merged.start_s = words[i].start_s;
                merged.end_s = words[i + len - 1].end_s;
                merged.text =
                    leading_punct(words[i].text) + entry.replacement + trailing_punct(words[i + len - 1].text);
                double p = 0.0;
                for (std::size_t k = i; k < i + len; ++k) {
                    p += words[k].probability;
                }
                merged.probability = p / static_cast<double>(len);
                out.push_back(std::move(merged));
                i += len;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            out.push_back(words[i]);
            ++i;
        }
    }
    return out;
}

std::string TranscriptCorrector::correct_text(const std::string& text) const {
    std::vector<models::Word> words;
    for (auto& w : split_words(text)) {
        words.push_back(models::Word{0.0, 0.0, std::move(w), 0.0});
    }
    return join_words(correct_words(words));
}

void TranscriptCorrector::correct(std::vector<models::TranscriptSegment>& segments) const {
    for (auto& segment : segments) {
        if (!segment.words.empty()) {
            segment.words = correct_words(segment.words);
            segment.text = join_words(segment.words);
        } else {
            segment.text = correct_text(segment.text);
        }
    }
}

}  // namespace tc
