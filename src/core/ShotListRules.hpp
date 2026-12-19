#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/Models.hpp"
#include "core/ShotTemplate.hpp"

namespace tc {

constexpr std::size_t kMaxShotsPerDay = 20;
constexpr std::size_t kMaxCasualShots = 12;
constexpr double kMaxShotMinDuration = 120.0;

struct ShotIssue {
    bool error{true};  // false = warning
    std::string item_id;
    std::string message;  // Indonesian, also sent back to the LLM
};

// Numbers that look like location facts (prices, opening hours, ticket costs, distances) and
// are not in `allowed` (the user's notes and the template texts): the LLM must not invent them.
std::vector<std::string> invented_facts(std::string_view text, std::string_view allowed);

// What a shot list must satisfy: ids unique, days inside the trip, every required template item
// still present on its day(s), at most kMaxShotsPerDay per day, sensible durations, casual trips
// short and vertical, and no invented location facts.
std::vector<ShotIssue> validate_shot_list(const models::ShotList& list, const models::Brief& brief,
                                          const ShotTemplate& tpl);

bool has_errors(const std::vector<ShotIssue>& issues);
std::string describe_issues(const std::vector<ShotIssue>& issues);

// Text the facts check accepts: location notes, destination and every template text.
std::string allowed_fact_text(const models::Brief& brief, const ShotTemplate& tpl);

}  // namespace tc
