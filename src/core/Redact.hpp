#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "core/Paths.hpp"

namespace tc {

// Replacements applied to anything that leaves the computer (diagnostic bundle, prompts).
struct RedactionRules {
    std::vector<std::pair<std::string, std::string>> replacements;  // literal -> placeholder

    // Home folder -> "~", data folder -> "<DATA>", family names from data/glossary.yaml -> role,
    // the server token (<DATA>/server/token) -> "<TOKEN>".
    static RedactionRules for_paths(const Paths& paths, const std::filesystem::path& home);
};

// Applies the literal replacements (longest first) and masks e-mail addresses.
std::string redact(std::string text, const RedactionRules& rules);

}  // namespace tc
