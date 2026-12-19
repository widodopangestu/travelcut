#include "core/ShotTemplate.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <set>

#include "core/JsonFile.hpp"
#include "core/Schema.hpp"
#include "core/Yaml.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::string_view kTemplatePrefix = "data/shot_templates/";
constexpr std::string_view kYaml = ".yaml";
constexpr int kMainDayMinTrip = 3;  // trips of 3+ days: day 1 is mostly travel

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string join(const std::vector<std::string>& items) {
    std::string out;
    for (const auto& i : items) {
        out += (out.empty() ? "" : ", ") + i;
    }
    return out;
}

void add_unique(std::vector<std::string>& to, const std::vector<std::string>& from) {
    for (const auto& f : from) {
        if (std::ranges::find(to, f) == to.end()) {
            to.push_back(f);
        }
    }
}

}  // namespace

std::string theme_id(models::Theme theme) {
    return nlohmann::json(theme).get<std::string>();
}

Result<ShotTemplate> load_shot_template(const Paths& paths, std::string_view id,
                                        std::span<const EmbeddedFile> defaults) {
    const std::string file_name = std::string(kTemplatePrefix) + std::string(id) + std::string(kYaml);
    const auto user_file = paths.shot_templates_dir() / (std::string(id) + std::string(kYaml));
    std::string text;
    std::string label = file_name;
    std::error_code ec;
    if (fs::exists(user_file, ec)) {
        auto read = read_text_file(user_file);
        if (!read) {
            return tl::unexpected(read.error());
        }
        text = std::move(*read);
        label = user_file.string();
    } else if (auto builtin = find_embedded(defaults, file_name)) {
        text = std::string(*builtin);
    } else {
        return make_error(ErrorCode::NotFound, "Belum ada template shot list untuk tema \"" + std::string(id) +
                                                   "\". Pilih tema pantai atau pegunungan di proyek, atau buat file " +
                                                   user_file.string() + " (contoh: data/shot_templates/pantai.yaml).");
    }
    auto json = yaml_to_json(text, label);
    if (!json) {
        return tl::unexpected(json.error());
    }
    if (auto valid = SchemaRegistry::builtin().validate("shot_template", *json, label); !valid) {
        return tl::unexpected(valid.error());
    }
    auto tpl = json->get<ShotTemplate>();
    std::set<std::string> ids;
    const auto check = [&](const std::vector<TemplateItem>& items) -> Result<void> {
        for (const auto& item : items) {
            if (!ids.insert(item.id).second) {
                return make_error(ErrorCode::Validation, "Id item \"" + item.id + "\" dipakai dua kali di " + label +
                                                             ". Setiap item, " +
                                                             "termasuk di sub-tipe, harus punya id sendiri.");
            }
        }
        return {};
    };
    if (auto ok = check(tpl.items); !ok) {
        return tl::unexpected(ok.error());
    }
    for (const auto& [name, subtype] : tpl.subtypes) {
        if (auto ok = check(subtype.items); !ok) {
            return tl::unexpected(ok.error());
        }
    }
    return tpl;
}

std::vector<std::string> shot_template_ids(const Paths& paths, std::span<const EmbeddedFile> defaults) {
    std::set<std::string> ids;
    for (const auto& f : defaults) {
        if (f.path.starts_with(kTemplatePrefix) && f.path.ends_with(kYaml)) {
            const auto name = f.path.substr(kTemplatePrefix.size());
            ids.emplace(name.substr(0, name.size() - kYaml.size()));
        }
    }
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(paths.shot_templates_dir(), ec)) {
        if (entry.path().extension() == kYaml) {
            ids.insert(entry.path().stem().string());
        }
    }
    return {ids.begin(), ids.end()};
}

Result<std::vector<std::string>> select_subtypes(const ShotTemplate& tpl, const models::Brief& brief) {
    std::vector<std::string> chosen;
    if (!brief.subtypes.empty()) {
        for (const auto& s : brief.subtypes) {
            if (!tpl.subtypes.contains(s)) {
                std::vector<std::string> known;
                known.reserve(tpl.subtypes.size());
                for (const auto& [name, subtype] : tpl.subtypes) {
                    known.push_back(name);
                }
                return make_error(ErrorCode::InvalidArgument,
                                  "Sub-tipe \"" + s + "\" tidak ada di template " + tpl.name +
                                      ". Pilihan: " + (known.empty() ? std::string("(tidak ada)") : join(known)) + ".");
            }
            chosen.push_back(s);
        }
        return chosen;
    }
    std::string text = lower(brief.destination + " " + brief.location_notes);
    for (const auto& a : brief.activities) {
        text += " " + lower(a);
    }
    for (const auto& [name, subtype] : tpl.subtypes) {
        const bool found = std::ranges::any_of(
            subtype.keywords, [&](const std::string& k) { return text.find(lower(k)) != std::string::npos; });
        if (found) {
            chosen.push_back(name);
        }
    }
    return chosen;
}

std::vector<int> template_days(std::string_view rule, int days) {
    days = std::max(days, 1);
    if (rule == "pertama") {
        return {1};
    }
    if (rule == "terakhir") {
        return {days};
    }
    if (rule == "setiap") {
        std::vector<int> all(static_cast<std::size_t>(days));
        for (int d = 1; d <= days; ++d) {
            all[static_cast<std::size_t>(d - 1)] = d;
        }
        return all;
    }
    return {days >= kMainDayMinTrip ? 2 : 1};  // "sekali"
}

std::map<std::string, const TemplateItem*> template_items(const ShotTemplate& tpl,
                                                          const std::vector<std::string>& subtypes) {
    std::map<std::string, const TemplateItem*> out;
    for (const auto& i : tpl.items) {
        out.emplace(i.id, &i);
    }
    for (const auto& s : subtypes) {
        if (const auto it = tpl.subtypes.find(s); it != tpl.subtypes.end()) {
            for (const auto& i : it->second.items) {
                out.emplace(i.id, &i);
            }
        }
    }
    return out;
}

models::ShotList expand_template(const ShotTemplate& tpl, const std::vector<std::string>& subtypes,
                                 const models::Brief& brief, const std::vector<std::string>& section_order) {
    const bool casual = brief.trip_type == models::TripType::Casual;
    models::ShotList list;
    list.template_id = tpl.id;
    list.subtypes = subtypes;
    list.tech_tips = tpl.tech_tips;
    list.safety = tpl.safety;

    std::vector<const TemplateItem*> source;
    source.reserve(tpl.items.size());
    for (const auto& i : tpl.items) {
        source.push_back(&i);
    }
    for (const auto& s : subtypes) {
        const auto it = tpl.subtypes.find(s);
        if (it == tpl.subtypes.end()) {
            continue;
        }
        add_unique(list.tech_tips, it->second.tech_tips);
        add_unique(list.safety, it->second.safety);
        for (const auto& i : it->second.items) {
            source.push_back(&i);
        }
    }

    for (const auto* t : source) {
        if (casual && !t->shorts) {
            continue;
        }
        for (const int day : template_days(t->day, brief.days)) {
            models::ShotItem item;
            item.id = std::format("h{}-{}", day, t->id);
            item.day = day;
            item.story_section = t->story_section;
            item.category = t->category;
            item.priority = t->priority;
            item.min_duration_s = t->min_duration_s;
            item.orientation = casual ? models::Orientation::Portrait : t->orientation;
            item.description = t->description;
            item.tips = t->tips;
            item.template_item = t->id;
            if (std::ranges::none_of(list.items, [&](const models::ShotItem& i) { return i.id == item.id; })) {
                list.items.push_back(std::move(item));
            }
        }
    }

    const auto rank = [&](const std::string& section) {
        const auto it = std::ranges::find(section_order, section);
        return static_cast<std::size_t>(std::distance(section_order.begin(), it));
    };
    std::ranges::stable_sort(list.items, [&](const models::ShotItem& a, const models::ShotItem& b) {
        if (a.day != b.day) {
            return a.day < b.day;
        }
        return rank(a.story_section) < rank(b.story_section);
    });
    if (casual) {
        list.warnings.emplace_back(
            "Trip santai: hanya shot ringkas untuk Shorts, direkam vertikal. Nikmati liburannya, kamera seperlunya.");
    }
    return list;
}

}  // namespace tc
