#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/Doctor.hpp"
#include "core/Error.hpp"
#include "core/Paths.hpp"
#include "core/Redact.hpp"

namespace tc {

struct DiagnoseSummary {
    std::filesystem::path output;
    std::vector<std::string> entries;  // names inside the zip
};

// Builds the "paket diagnosis": logs + settings + tool versions, with personal data redacted.
// Never includes footage, audio, transcripts, glossary, locations, or anything outside logs and
// settings.
Result<DiagnoseSummary> create_diagnostic_bundle(const Paths& paths, const std::optional<std::string>& project,
                                                 const DoctorReport& doctor, const RedactionRules& rules,
                                                 const std::filesystem::path& output);

}  // namespace tc
