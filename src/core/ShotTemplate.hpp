#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/Embedded.hpp"
#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Models.hpp"
#include "core/Paths.hpp"

namespace tc {

// One shot of a template (data/shot_templates/<theme>.yaml). `day` is a rule:
// "pertama" (day 1), "setiap" (every day), "sekali" (once, on the main day), "terakhir".
struct TemplateItem {
    std::string id;
    std::string day{"sekali"};
    std::string story_section;
    models::ShotCategory category{models::ShotCategory::Establishing};
    models::ShotPriority priority{models::ShotPriority::Good};
    double min_duration_s{3.0};
    models::Orientation orientation{models::Orientation::Landscape};
    std::string description;
    std::string tips;
    bool shorts{false};  // part of the short list for a casual trip (recorded vertically)
};
TC_DEFINE_JSON(TemplateItem, id, day, story_section, category, priority, min_duration_s, orientation, description, tips,
               shorts)

struct TemplateSubtype {
    std::string name;
    std::vector<std::string> keywords;
    std::string best_time;
    std::vector<std::string> tech_tips;
    std::vector<std::string> safety;
    std::vector<TemplateItem> items;
};
TC_DEFINE_JSON(TemplateSubtype, name, keywords, best_time, tech_tips, safety, items)

struct ShotBalance {
    std::map<std::string, double> min_share;    // shot category -> minimum share of usable seconds
    std::vector<models::ShotCategory> per_day;  // categories every recorded day should have
};
TC_DEFINE_JSON(ShotBalance, min_share, per_day)

struct ShotTemplate {
    int schema_version{1};
    std::string id;
    models::Theme theme{models::Theme::Other};
    std::string name;
    std::string best_time;
    std::vector<std::string> tech_tips;
    std::vector<std::string> safety;
    std::vector<TemplateItem> items;
    std::map<std::string, TemplateSubtype> subtypes;
    ShotBalance balance;
};
TC_DEFINE_JSON(ShotTemplate, schema_version, id, theme, name, best_time, tech_tips, safety, items, subtypes, balance)

// "pantai" for Theme::Beach, "pegunungan" for Theme::Mountain, "lainnya" otherwise.
std::string theme_id(models::Theme theme);

// The user's data/shot_templates/<id>.yaml if present, otherwise the built-in default.
Result<ShotTemplate> load_shot_template(const Paths& paths, std::string_view id,
                                        std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// Every template id: built-in and the user's own files, sorted.
std::vector<std::string> shot_template_ids(const Paths& paths,
                                           std::span<const EmbeddedFile> defaults = embedded::defaults_files());

// The sub-types to use: the brief's own choice (each must exist in the template), otherwise
// those whose keywords appear in the destination, activities or location notes.
Result<std::vector<std::string>> select_subtypes(const ShotTemplate& tpl, const models::Brief& brief);

// The day a template item lands on for a trip of `days` days ("sekali": day 2 when the trip has
// at least 3 days, the first day being mostly travel; otherwise day 1).
std::vector<int> template_days(std::string_view rule, int days);

// Turns the template into a shot list for the brief: every item placed on its day(s), ids
// "h<day>-<template item>", tips and safety merged from the template and sub-types. A casual
// trip keeps only the Shorts items, recorded vertically. `section_order` sorts items within a
// day (story sections of the video format); unknown sections go last.
models::ShotList expand_template(const ShotTemplate& tpl, const std::vector<std::string>& subtypes,
                                 const models::Brief& brief, const std::vector<std::string>& section_order = {});

// All template items for the chosen sub-types, by id.
std::map<std::string, const TemplateItem*> template_items(const ShotTemplate& tpl,
                                                          const std::vector<std::string>& subtypes);

}  // namespace tc
