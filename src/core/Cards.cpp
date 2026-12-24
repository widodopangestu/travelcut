#include "core/Cards.hpp"

#include <array>
#include <cmath>
#include <format>
#include <sstream>

namespace tc {

namespace {
constexpr std::size_t kQuoteChars = 46;
constexpr int kMinScore = 1;
constexpr int kMaxScore = 5;
constexpr std::size_t kMaxQuote = 160;
constexpr std::size_t kMaxKidsOnCard = 4;
}  // namespace

std::string rupiah(std::int64_t amount) {
    const bool negative = amount < 0;
    std::string digits = std::to_string(negative ? -amount : amount);
    std::string out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) {
            out += '.';
        }
        out += digits[i];
    }
    return std::string(negative ? "-Rp " : "Rp ") + out;
}

std::string cost_category_label(models::CostCategory category) {
    switch (category) {
    case models::CostCategory::Transport:
        return "Transportasi";
    case models::CostCategory::Lodging:
        return "Penginapan";
    case models::CostCategory::Ticket:
        return "Tiket masuk";
    case models::CostCategory::Food:
        return "Makan";
    default:
        return "Lainnya";
    }
}

CostSummary summarize_costs(const models::Costs& costs) {
    CostSummary s;
    constexpr std::array kOrder = {models::CostCategory::Transport, models::CostCategory::Lodging,
                                   models::CostCategory::Ticket, models::CostCategory::Food,
                                   models::CostCategory::Other};
    for (const auto c : kOrder) {
        std::int64_t sum = 0;
        bool any = false;
        for (const auto& i : costs.items) {
            if (i.category == c) {
                sum += i.amount;
                any = true;
            }
        }
        if (any) {
            s.per_category.push_back({c, cost_category_label(c), sum});
            s.total += sum;
        }
    }
    if (costs.people && *costs.people > 0) {
        s.per_person = static_cast<std::int64_t>(std::llround(static_cast<double>(s.total) / *costs.people));
    }
    return s;
}

std::optional<CardContent> cost_card(const models::Costs& costs) {
    const auto s = summarize_costs(costs);
    if (s.per_category.empty()) {
        return std::nullopt;
    }
    CardContent card;
    card.title = "Total biaya trip";
    for (const auto& c : s.per_category) {
        card.lines.push_back({CardLine::Kind::Row, c.label, rupiah(c.amount)});
    }
    card.lines.push_back({CardLine::Kind::Total, "Total", rupiah(s.total)});
    if (s.per_person && costs.people) {
        card.lines.push_back(
            {CardLine::Kind::Row, std::format("Untuk {} orang", *costs.people), rupiah(*s.per_person) + "/orang"});
    }
    if (!costs.note.empty()) {
        card.lines.push_back({CardLine::Kind::Note, costs.note, ""});
    }
    return card;
}

double kid_score(const models::KidScores& scores) {
    const double avg = (scores.fun + scores.food + scores.scenery) / 3.0;
    return std::round(avg * 10.0) / 10.0;
}

std::vector<std::string> wrap_words(const std::string& text, std::size_t max_chars) {
    std::vector<std::string> lines;
    std::istringstream words(text);
    std::string word;
    std::string line;
    while (words >> word) {
        if (!line.empty() && line.size() + 1 + word.size() > max_chars) {
            lines.push_back(line);
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

std::optional<CardContent> kids_card(const models::KidsRating& rating) {
    if (rating.kids.empty()) {
        return std::nullopt;
    }
    CardContent card;
    card.title = "Nilai dari Anak-Anak";
    // The panel must fit inside the safe area: quotes only for up to two children, at most four.
    const bool quotes = rating.kids.size() <= 2;
    std::size_t shown = 0;
    for (const auto& k : rating.kids) {
        if (++shown > kMaxKidsOnCard) {
            card.lines.push_back(
                {CardLine::Kind::Note, std::format("dan {} anak lainnya", rating.kids.size() - kMaxKidsOnCard), ""});
            break;
        }
        const std::string who = k.age ? std::format("{} ({} th)", k.role, *k.age) : k.role;
        card.lines.push_back({CardLine::Kind::Total, who, std::format("{:.1f}/5", kid_score(k.scores))});
        card.lines.push_back({CardLine::Kind::Row,
                              std::format("Seru {} · Makanan {} · Pemandangan {} · Capek {}", k.scores.fun,
                                          k.scores.food, k.scores.scenery, k.scores.tiredness),
                              ""});
        if (quotes && !k.quote.empty()) {
            auto lines = wrap_words("“" + k.quote + "”", kQuoteChars);
            if (lines.size() > 2) {
                lines.resize(2);
                lines.back() += "…";
            }
            for (const auto& l : lines) {
                card.lines.push_back({CardLine::Kind::Quote, l, ""});
            }
        }
    }
    return card;
}

std::vector<std::string> check_costs(const models::Costs& costs) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < costs.items.size(); ++i) {
        const auto& item = costs.items[i];
        if (item.description.empty()) {
            out.push_back(std::format("Biaya ke-{}: isi keterangannya.", i + 1));
        }
        if (item.amount < 0) {
            out.push_back(std::format("Biaya ke-{}: jumlah tidak boleh negatif.", i + 1));
        }
    }
    return out;
}

std::vector<std::string> check_kids_rating(const models::KidsRating& rating) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < rating.kids.size(); ++i) {
        const auto& k = rating.kids[i];
        const auto label = k.role.empty() ? std::format("Anak ke-{}", i + 1) : k.role;
        if (k.role.empty()) {
            out.push_back(label + ": isi panggilan atau peran (misalnya Kakak), bukan nama lengkap.");
        }
        for (const int s : {k.scores.fun, k.scores.food, k.scores.scenery, k.scores.tiredness}) {
            if (s < kMinScore || s > kMaxScore) {
                out.push_back(label + ": nilai harus 1 sampai 5.");
                break;
            }
        }
        if (k.quote.size() > kMaxQuote) {
            out.push_back(label + ": kutipan maksimal 160 huruf.");
        }
    }
    return out;
}

}  // namespace tc
