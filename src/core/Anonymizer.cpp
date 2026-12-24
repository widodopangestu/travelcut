#include "core/Anonymizer.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <utility>

namespace tc {

namespace {

constexpr std::string_view kDefaultRole = "Anggota";

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

// Letters, digits and every byte of a UTF-8 sequence count as part of a word.
bool word_byte(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || u >= 0x80;  // NOLINT(readability-magic-numbers)
}

struct Rule {
    std::string from;  // compared case-insensitively when `ignore_case`
    std::string to;
};

// Replaces whole-word matches; rules are tried longest first at every position.
std::string replace_words(std::string_view text, std::vector<Rule> rules, bool ignore_case) {
    std::erase_if(rules, [](const Rule& r) { return r.from.empty(); });
    if (rules.empty()) {
        return std::string(text);
    }
    std::ranges::stable_sort(rules, std::ranges::greater{}, [](const Rule& r) { return r.from.size(); });
    const std::string haystack = ignore_case ? lower(text) : std::string(text);
    if (ignore_case) {
        for (auto& r : rules) {
            r.from = lower(r.from);
        }
    }
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const bool at_start = i == 0 || !word_byte(text[i - 1]);
        const Rule* hit = nullptr;
        if (at_start) {
            for (const auto& r : rules) {
                if (haystack.compare(i, r.from.size(), r.from) == 0) {
                    const std::size_t end = i + r.from.size();
                    if (end == text.size() || !word_byte(text[end])) {
                        hit = &r;
                        break;
                    }
                }
            }
        }
        if (hit != nullptr) {
            out += hit->to;
            i += hit->from.size();
        } else {
            out += text[i];
            ++i;
        }
    }
    return out;
}

}  // namespace

Anonymizer::Anonymizer(std::vector<AnonymousPerson> people) : people_(std::move(people)) {}

Anonymizer Anonymizer::from(const Glossary* glossary, const std::vector<models::FamilyMember>* members) {
    std::vector<AnonymousPerson> people;
    const auto add = [&people](const std::string& name, const std::string& role,
                               const std::vector<std::string>& aliases) {
        const auto clean = trim(name);
        if (clean.empty()) {
            return;
        }
        auto known =
            std::ranges::find_if(people, [&](const AnonymousPerson& p) { return lower(p.name) == lower(clean); });
        if (known == people.end()) {
            people.push_back({clean, trim(role).empty() ? std::string(kDefaultRole) : trim(role), {clean}});
            known = people.end() - 1;
        }
        for (const auto& alias : aliases) {
            const auto a = trim(alias);
            if (!a.empty() &&
                std::ranges::none_of(known->spellings, [&](const auto& s) { return lower(s) == lower(a); })) {
                known->spellings.push_back(a);
            }
        }
    };
    if (glossary != nullptr) {
        for (const auto& p : glossary->family) {
            add(p.name, p.role, p.aliases);
        }
    }
    if (members != nullptr) {
        for (const auto& m : *members) {
            add(m.name, m.role, {});
        }
    }
    // Every role must point back to one person.
    std::map<std::string, int> count;
    for (const auto& p : people) {
        ++count[lower(p.role)];
    }
    std::map<std::string, int> next;
    for (auto& p : people) {
        if (count[lower(p.role)] > 1) {
            p.role += " " + std::to_string(++next[lower(p.role)]);
        }
    }
    return Anonymizer(std::move(people));
}

std::string Anonymizer::hide(std::string_view text) const {
    std::vector<Rule> rules;
    for (const auto& p : people_) {
        for (const auto& s : p.spellings) {
            rules.push_back({s, p.role});
        }
    }
    return replace_words(text, std::move(rules), true);
}

std::string Anonymizer::reveal(std::string_view text) const {
    std::vector<Rule> rules;
    rules.reserve(people_.size());
    for (const auto& p : people_) {
        rules.push_back({p.role, p.name});
    }
    return replace_words(text, std::move(rules), false);
}

nlohmann::json Anonymizer::reveal(const nlohmann::json& value) const {
    if (value.is_string()) {
        return reveal(std::string_view(value.get_ref<const std::string&>()));
    }
    if (value.is_array() || value.is_object()) {
        nlohmann::json out = value;
        for (auto& item : out) {
            item = reveal(item);
        }
        return out;
    }
    return value;
}

}  // namespace tc
