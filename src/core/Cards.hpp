#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/Models.hpp"

namespace tc {

// "Rp 1.250.000"
std::string rupiah(std::int64_t amount);

struct CostTotal {
    models::CostCategory category{models::CostCategory::Other};
    std::string label;  // "Transportasi"
    std::int64_t amount{0};
};

struct CostSummary {
    std::vector<CostTotal> per_category;  // in a fixed order, categories without costs left out
    std::int64_t total{0};
    std::optional<std::int64_t> per_person;  // when costs.people is set
};

CostSummary summarize_costs(const models::Costs& costs);
std::string cost_category_label(models::CostCategory category);

// One line of an on-screen card.
struct CardLine {
    enum class Kind { Row, Total, Quote, Note };
    Kind kind{Kind::Row};
    std::string left;
    std::string right;  // right-aligned value (rows and totals)
};

struct CardContent {
    std::string title;
    std::vector<CardLine> lines;
};

// "Total biaya trip": one row per category, the total, per person, the note. Empty when there
// are no costs.
std::optional<CardContent> cost_card(const models::Costs& costs);

// "Nilai dari Anak-Anak": per child the scores and the quote. Empty when there are no children.
std::optional<CardContent> kids_card(const models::KidsRating& rating);

// Average of fun, food and scenery (tiredness is not a quality), one decimal.
double kid_score(const models::KidScores& scores);

// Problems in costs / kids ratings typed by the user (Indonesian), for the API.
std::vector<std::string> check_costs(const models::Costs& costs);
std::vector<std::string> check_kids_rating(const models::KidsRating& rating);

// Splits text into lines of at most `max_chars` characters at spaces.
std::vector<std::string> wrap_words(const std::string& text, std::size_t max_chars);

}  // namespace tc
