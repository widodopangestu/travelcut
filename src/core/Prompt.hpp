#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>

#include "core/Embedded.hpp"
#include "core/Error.hpp"

namespace tc {

// An LLM prompt from prompts/<name>.md:
//
//   ---
//   name: describe_keyframe
//   version: 3
//   schema: llm/describe_keyframe      (answer schema in schemas/<schema>.schema.json)
//   ---
//   # System
//   ...
//   # User
//   ... {{placeholder}} ...
//
// Prompts live only in prompts/*.md (compiled into the binary) and carry a version that is
// recorded with every AI result.
struct Prompt {
    std::string name;
    int version{0};
    std::string schema;
    std::string system;
    std::string user;
};

Result<Prompt> parse_prompt(std::string_view text, std::string_view label);
Result<Prompt> load_prompt(std::string_view name, std::span<const EmbeddedFile> files = embedded::prompt_files());

// Replaces every {{key}}; a placeholder without a value is an error (never sent half-filled).
Result<std::string> fill_template(std::string_view text, const std::map<std::string, std::string>& values);

}  // namespace tc
