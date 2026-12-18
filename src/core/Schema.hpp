#pragma once

#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Embedded.hpp"
#include "core/Error.hpp"

namespace tc {

// One problem found while validating a document against its JSON schema.
struct SchemaViolation {
    std::string pointer;  // JSON pointer, e.g. "/clips/0/duration_s"
    std::string message;  // validator message (technical, English)
};

// Validates documents against the schemas in schemas/<kind>.schema.json.
class SchemaRegistry {
public:
    explicit SchemaRegistry(std::span<const EmbeddedFile> schema_files);
    ~SchemaRegistry();
    SchemaRegistry(const SchemaRegistry&) = delete;
    SchemaRegistry& operator=(const SchemaRegistry&) = delete;
    SchemaRegistry(SchemaRegistry&&) = delete;
    SchemaRegistry& operator=(SchemaRegistry&&) = delete;

    // Registry over the schemas compiled into the binary.
    static const SchemaRegistry& builtin();

    [[nodiscard]] bool has(std::string_view kind) const;

    // Returns all violations (empty when valid); an error if the schema itself is missing/broken.
    [[nodiscard]] Result<std::vector<SchemaViolation>> violations(std::string_view kind,
                                                                  const nlohmann::json& document) const;

    // Validation error message in Indonesian naming `label` (usually a file name).
    [[nodiscard]] Result<void> validate(std::string_view kind, const nlohmann::json& document,
                                        std::string_view label) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Validates `document` against a self-contained schema (no external "$ref"), e.g. the answer
// schema of an LLM prompt. An unusable schema is reported as one violation.
std::vector<SchemaViolation> schema_violations(const nlohmann::json& schema, const nlohmann::json& document);

// "/pointer: message" lines for error details, at most `limit` of them.
std::string describe_violations(const std::vector<SchemaViolation>& violations, std::size_t limit = 5);

}  // namespace tc
