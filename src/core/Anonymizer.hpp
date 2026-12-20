#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Glossary.hpp"
#include "core/Models.hpp"

namespace tc {

// One person as Claude sees them: every way of writing the name becomes `role`.
struct AnonymousPerson {
    std::string name;                    // shown again in the answer
    std::string role;                    // unique: "Kakak", "Anak 1", ...
    std::vector<std::string> spellings;  // name and aliases, as written in the data
};
TC_DEFINE_JSON(AnonymousPerson, name, role, spellings)

// Paste mode (Fase 12): family names are replaced by their roles before a prompt leaves the
// computer and put back in the answer. Names come from data/glossary.yaml and the trip brief.
class Anonymizer {
public:
    Anonymizer() = default;
    explicit Anonymizer(std::vector<AnonymousPerson> people);

    // Glossary people first, then brief members not already known (matched by name, case ignored).
    // Roles shared by several people get a number ("Anak 1", "Anak 2").
    static Anonymizer from(const Glossary* glossary, const std::vector<models::FamilyMember>* members);

    [[nodiscard]] const std::vector<AnonymousPerson>& people() const { return people_; }
    [[nodiscard]] bool empty() const { return people_.empty(); }

    // Whole words only, case ignored; the longest spelling wins ("Kak Rara" before "Rara").
    [[nodiscard]] std::string hide(std::string_view text) const;
    // Roles back to names, in every string of the answer (keys stay as they are).
    [[nodiscard]] std::string reveal(std::string_view text) const;
    [[nodiscard]] nlohmann::json reveal(const nlohmann::json& value) const;

private:
    std::vector<AnonymousPerson> people_;
};

}  // namespace tc
