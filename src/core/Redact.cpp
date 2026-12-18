#include "core/Redact.hpp"

#include <algorithm>
#include <regex>
#include <system_error>

#include "core/JsonFile.hpp"
#include "core/Yaml.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

void replace_all(std::string& text, const std::string& from, const std::string& to) {
    if (from.empty()) {
        return;
    }
    for (std::size_t pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos + to.size())) {
        text.replace(pos, from.size(), to);
    }
}

// Reads `family: [{name, role}]` from data/glossary.yaml when it exists (format owned by Phase 2).
void add_family_names(const Paths& paths, RedactionRules& rules) {
    std::error_code ec;
    if (!fs::exists(paths.glossary_file(), ec)) {
        return;
    }
    auto text = read_text_file(paths.glossary_file());
    if (!text) {
        return;
    }
    auto json = yaml_to_json(*text, "glossary.yaml");
    if (!json || !json->is_object() || !json->contains("family") || !(*json)["family"].is_array()) {
        return;
    }
    for (const auto& member : (*json)["family"]) {
        if (member.is_object() && member.contains("name") && member["name"].is_string()) {
            const std::string role =
                member.contains("role") && member["role"].is_string() ? member["role"].get<std::string>() : "Anggota";
            rules.replacements.emplace_back(member["name"].get<std::string>(), "<" + role + ">");
        }
    }
}

}  // namespace

RedactionRules RedactionRules::for_paths(const Paths& paths, const fs::path& home) {
    RedactionRules rules;
    rules.replacements.emplace_back(paths.root().string(), "<DATA>");
    if (!home.empty()) {
        rules.replacements.emplace_back(home.string(), "~");
    }
    add_family_names(paths, rules);
    // The LAN token of travelcut-server must never leave the computer.
    if (auto token = read_text_file(paths.server_dir() / "token")) {
        std::string t = *token;
        std::erase_if(t, [](char c) { return c == '\n' || c == '\r' || c == ' '; });
        if (!t.empty()) {
            rules.replacements.emplace_back(t, "<TOKEN>");
        }
    }
    return rules;
}

std::string redact(std::string text, const RedactionRules& rules) {
    auto ordered = rules.replacements;
    std::ranges::sort(ordered, [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    for (const auto& [from, to] : ordered) {
        replace_all(text, from, to);
    }
    static const std::regex email(R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})");
    return std::regex_replace(text, email, "<email>");
}

}  // namespace tc
