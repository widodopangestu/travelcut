#include "core/ShotListRules.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <regex>
#include <set>

namespace tc {

namespace {

std::string squash(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const unsigned char c : text) {
        if (std::isspace(c) == 0) {
            out.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    return out;
}

const std::regex& price_pattern() {
    static const std::regex re(R"((rp\.?\s*\d[\d.,]*)|(\d[\d.,]*\s*(ribu|rb|juta|jt)\b))", std::regex::icase);
    return re;
}

const std::regex& distance_pattern() {
    static const std::regex re(R"(\d+([.,]\d+)?\s*(km|kilometer|mdpl)\b)", std::regex::icase);
    return re;
}

const std::regex& clock_pattern() {
    static const std::regex re(R"(((jam|pukul)\s*\d{1,2}([.:]\d{2})?)|(\b\d{1,2}[.:]\d{2}\b))", std::regex::icase);
    return re;
}

// Opening hours: a clock time in a text about opening, closing or tickets.
bool about_opening(std::string_view text) {
    static const std::regex re(R"(\b(buka|tutup|operasional|loket|tiket|karcis)\b)", std::regex::icase);
    const std::string s(text);
    return std::regex_search(s, re);
}

void collect(const std::string& text, const std::regex& re, const std::string& allowed, std::vector<std::string>& out) {
    for (auto it = std::sregex_iterator(text.begin(), text.end(), re); it != std::sregex_iterator(); ++it) {
        const std::string found = it->str();
        if (allowed.find(squash(found)) == std::string::npos && std::ranges::find(out, found) == out.end()) {
            out.push_back(found);
        }
    }
}

std::string category_name(models::ShotCategory c) {
    return nlohmann::json(c).get<std::string>();
}

}  // namespace

std::vector<std::string> invented_facts(std::string_view text, std::string_view allowed) {
    const std::string s(text);
    const std::string allowed_squashed = squash(allowed);
    std::vector<std::string> out;
    collect(s, price_pattern(), allowed_squashed, out);
    collect(s, distance_pattern(), allowed_squashed, out);
    if (about_opening(s)) {
        collect(s, clock_pattern(), allowed_squashed, out);
    }
    return out;
}

std::string allowed_fact_text(const models::Brief& brief, const ShotTemplate& tpl) {
    std::string out = brief.destination + "\n" + brief.location_notes + "\n" + tpl.best_time + "\n";
    const auto add_items = [&](const std::vector<TemplateItem>& items) {
        for (const auto& i : items) {
            out += i.description + "\n" + i.tips + "\n";
        }
    };
    const auto add_lines = [&](const std::vector<std::string>& lines) {
        for (const auto& l : lines) {
            out += l + "\n";
        }
    };
    add_items(tpl.items);
    add_lines(tpl.tech_tips);
    add_lines(tpl.safety);
    for (const auto& [name, s] : tpl.subtypes) {
        out += s.best_time + "\n";
        add_items(s.items);
        add_lines(s.tech_tips);
        add_lines(s.safety);
    }
    return out;
}

std::vector<ShotIssue> validate_shot_list(const models::ShotList& list, const models::Brief& brief,
                                          const ShotTemplate& tpl) {
    std::vector<ShotIssue> issues;
    const auto error = [&](const std::string& id, std::string message) {
        issues.push_back({true, id, std::move(message)});
    };
    if (list.items.empty()) {
        error("", "Shot list kosong. Buat minimal satu shot untuk setiap hari trip.");
        return issues;
    }
    const std::string allowed = allowed_fact_text(brief, tpl);
    std::set<std::string> ids;
    std::map<int, std::size_t> per_day;
    for (const auto& item : list.items) {
        if (!ids.insert(item.id).second) {
            error(item.id, std::format("Id \"{}\" dipakai lebih dari satu kali.", item.id));
        }
        if (item.day < 1 || item.day > brief.days) {
            error(item.id, std::format("Shot \"{}\" ada di hari ke-{}, padahal trip hanya {} hari.", item.description,
                                       item.day, brief.days));
        } else {
            ++per_day[item.day];
        }
        if (item.description.empty()) {
            error(item.id, "Shot tanpa deskripsi. Tulis apa yang harus direkam.");
        }
        if (item.min_duration_s <= 0.0 || item.min_duration_s > kMaxShotMinDuration) {
            error(item.id, std::format("Durasi minimal shot \"{}\" harus antara 1 dan {:.0f} detik.", item.description,
                                       kMaxShotMinDuration));
        }
        if (brief.trip_type == models::TripType::Casual && item.orientation != models::Orientation::Portrait) {
            error(item.id,
                  std::format("Trip santai hanya untuk Shorts: shot \"{}\" harus vertikal.", item.description));
        }
        for (const auto& fact : invented_facts(item.description + "\n" + item.tips, allowed)) {
            error(item.id, std::format("Shot \"{}\" menyebut \"{}\" yang tidak ada di catatan lokasi. Jangan "
                                       "menulis harga, jam buka, atau jarak yang tidak ada di catatan.",
                                       item.description, fact));
        }
    }
    for (const auto& [day, count] : per_day) {
        if (count > kMaxShotsPerDay) {
            error("", std::format("Hari ke-{} punya {} shot; maksimal {} agar tetap menikmati liburan.", day, count,
                                  kMaxShotsPerDay));
        }
    }
    if (brief.trip_type == models::TripType::Casual && list.items.size() > kMaxCasualShots) {
        error("", std::format("Trip santai maksimal {} shot (sekarang {}). Pilih yang paling penting untuk Shorts.",
                              kMaxCasualShots, list.items.size()));
    }

    // Required template items must stay on every day the template puts them.
    const auto required = expand_template(tpl, list.subtypes, brief);
    for (const auto& r : required.items) {
        if (r.priority != models::ShotPriority::Required) {
            continue;
        }
        const bool kept = std::ranges::any_of(list.items, [&](const models::ShotItem& i) {
            return i.day == r.day && i.template_item == r.template_item;
        });
        if (!kept) {
            error(r.id, std::format("Shot wajib \"{}\" ({}) di hari ke-{} hilang. Shot wajib dari template tidak "
                                    "boleh dihapus; ubah deskripsinya jika perlu, dengan template_item \"{}\".",
                                    r.description, category_name(r.category), r.day, r.template_item.value_or("")));
        }
    }
    for (int day = 1; day <= brief.days; ++day) {
        if (!per_day.contains(day)) {
            issues.push_back({false, "", std::format("Hari ke-{} belum punya shot.", day)});
        }
    }
    return issues;
}

bool has_errors(const std::vector<ShotIssue>& issues) {
    return std::ranges::any_of(issues, [](const ShotIssue& i) { return i.error; });
}

std::string describe_issues(const std::vector<ShotIssue>& issues) {
    std::string out;
    for (const auto& i : issues) {
        out += std::string(i.error ? "- " : "- (peringatan) ") + i.message + "\n";
    }
    return out;
}

}  // namespace tc
