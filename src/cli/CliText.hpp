#pragma once

#include <string>

#include <CLI/CLI.hpp>

namespace tc::cli {

// Translates CLI11's built-in labels (usage, options, required, ...) to Indonesian.
void localize(CLI::App& app);

// Indonesian message for a CLI11 parse error, ending with a hint to run --help.
std::string describe_parse_error(const CLI::Error& error, const std::string& program);

}  // namespace tc::cli
