#include "core/Format.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

#include "core/JsonFile.hpp"
#include "core/Schema.hpp"
#include "core/Yaml.hpp"

namespace tc {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMaxFormatId = 48;
constexpr double kShareTolerance = 0.01;
constexpr std::string_view kFormatPrefix = "data/formats/";
constexpr std::string_view kYaml = ".yaml";
constexpr double kMinSharedSeconds = 1.0;

std::string seconds_text(double s) {
    return std::format("{:.0f} detik", s);
}
}  // namespace

const FormatSection* VideoFormat::section(std::string_view section_id) const {
    const auto it = std::ranges::find_if(sections, [&](const FormatSection& s) { return s.id == section_id; });
    return it == sections.end() ? nullptr : &*it;
}

Result<VideoFormat> load_format(const Paths& paths, std::string_view id, std::span<const EmbeddedFile> defaults) {
    // Ids come from project.json and the web API: never let one leave data/formats/.
    if (id.empty() || id.size() > kMaxFormatId || !std::ranges::all_of(id, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        })) {
        return make_error(ErrorCode::InvalidArgument,
                          "Id format \"" + std::string(id) + "\" tidak sah: pakai huruf kecil, angka, - atau _.");
    }
    const std::string file_name = "data/formats/" + std::string(id) + ".yaml";
    const auto user_file = paths.data_dir() / "formats" / (std::string(id) + ".yaml");
    std::string text;
    std::string label = file_name;
    std::error_code ec;
    if (std::filesystem::exists(user_file, ec)) {
        auto read = read_text_file(user_file);
        if (!read) {
            return tl::unexpected(read.error());
        }
        text = std::move(*read);
        label = user_file.string();
    } else if (auto builtin = find_embedded(defaults, file_name)) {
        text = std::string(*builtin);
    } else if (const auto base = format_of_output(id); base != id) {
        return load_format(paths, base, defaults);  // an output id such as "shorts-2"
    } else {
        return make_error(ErrorCode::NotFound, "Format video \"" + std::string(id) + "\" tidak dikenal. Buat file " +
                                                   user_file.string() + " atau pilih format lain di project.json.");
    }
    auto json = yaml_to_json(text, label);
    if (!json) {
        return tl::unexpected(json.error());
    }
    return parse_format(*json, label);
}

Result<VideoFormat> parse_format(const nlohmann::json& json, const std::string& label) {
    if (auto valid = SchemaRegistry::builtin().validate("format", json, label); !valid) {
        return tl::unexpected(valid.error());
    }
    auto format = json.get<VideoFormat>();
    if (const auto issues = validate_format(format); !issues.empty()) {
        std::string detail;
        for (const auto& i : issues) {
            detail += "- " + i.message + "\n";
        }
        return make_error(ErrorCode::Validation, "Format video di " + label + " belum benar: " + issues.front().message,
                          detail);
    }
    return format;
}

std::vector<FormatIssue> validate_format(const VideoFormat& f) {
    std::vector<FormatIssue> out;
    double total = 0.0;
    std::set<std::string> ids;
    bool any_required = false;
    for (std::size_t i = 0; i < f.sections.size(); ++i) {
        const auto& s = f.sections[i];
        total += s.share;
        if (!ids.insert(s.id).second) {
            out.push_back({std::format("sections.{}.id", i), "Id bagian \"" + s.id + "\" dipakai lebih dari sekali."});
        }
        if (s.share * f.target_duration_s < kMinSharedSeconds) {
            out.push_back({std::format("sections.{}.share", i),
                           "Bagian \"" + s.title + "\" terlalu kecil: kurang dari 1 detik dari target durasi."});
        }
        any_required = any_required || !s.optional;
    }
    if (std::abs(total - 1.0) > kShareTolerance) {
        out.push_back(
            {"sections", std::format("Jumlah porsi semua bagian harus 100%, sekarang {:.0f}%.", total * 100)});
    }
    if (!f.sections.empty() && !any_required) {
        out.push_back({"sections", "Minimal satu bagian harus wajib (bukan opsional)."});
    }
    if (f.min_duration_s > f.target_duration_s) {
        out.push_back({"min_duration_s", "Durasi minimum (" + seconds_text(f.min_duration_s) +
                                             ") lebih panjang dari target (" + seconds_text(f.target_duration_s) +
                                             ")."});
    }
    if (f.max_duration_s && *f.max_duration_s < f.target_duration_s) {
        out.push_back({"max_duration_s", "Durasi maksimum (" + seconds_text(*f.max_duration_s) +
                                             ") lebih pendek dari target (" + seconds_text(f.target_duration_s) +
                                             ")."});
    }
    if (!f.sections.empty() && f.end_screen_s > 0.0) {
        const double last = f.sections.back().share * f.target_duration_s;
        if (f.end_screen_s > last + kMinSharedSeconds) {
            out.push_back({"end_screen_s", "End screen (" + seconds_text(f.end_screen_s) +
                                               ") lebih panjang dari bagian terakhir \"" + f.sections.back().title +
                                               "\" (" + seconds_text(last) + ")."});
        }
    }
    if (f.min_segment_s * 3 > f.target_duration_s) {
        out.push_back({"min_segment_s", "Segmen minimal terlalu panjang dibanding target durasi."});
    }
    if (f.planner == FormatPlanner::Shorts && !f.portrait()) {
        out.push_back({"planner", "Penyusun Shorts hanya untuk format vertikal 9:16."});
    }
    if (f.outputs > 1 && f.planner != FormatPlanner::Shorts) {
        out.push_back({"outputs", "Lebih dari satu video per trip hanya untuk format dengan penyusun Shorts."});
    }
    const auto check_card = [&](const std::optional<std::string>& section, std::string_view name) {
        if (section && f.section(*section) == nullptr) {
            out.push_back({"cards." + std::string(name),
                           "Kartu " + std::string(name) + " memakai bagian \"" + *section + "\" yang tidak ada."});
        }
    };
    check_card(f.cards.biaya, "biaya");
    check_card(f.cards.nilai_anak, "nilai_anak");
    std::set<std::string> shot_ids;
    for (const auto& shot : f.extra_shots) {
        if (!shot_ids.insert(shot.id).second) {
            out.push_back({"extra_shots", "Id shot tambahan \"" + shot.id + "\" dipakai lebih dari sekali."});
        }
    }
    return out;
}

std::vector<std::string> format_ids(const Paths& paths, std::span<const EmbeddedFile> defaults) {
    std::set<std::string> ids;
    for (const auto& f : defaults) {
        if (f.path.starts_with(kFormatPrefix) && f.path.ends_with(kYaml)) {
            const auto name = f.path.substr(kFormatPrefix.size());
            ids.emplace(name.substr(0, name.size() - kYaml.size()));
        }
    }
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(paths.data_dir() / "formats", ec)) {
        if (entry.path().extension() == kYaml) {
            ids.insert(entry.path().stem().string());
        }
    }
    return {ids.begin(), ids.end()};
}

Result<void> save_format(const Paths& paths, const std::string& id, const nlohmann::json& document) {
    if (document.value("id", std::string()) != id) {
        return make_error(ErrorCode::InvalidArgument, "Id format di isi file harus \"" + id + "\".");
    }
    auto format = parse_format(document, "format " + id);
    if (!format) {
        return tl::unexpected(format.error());
    }
    const std::string header =
        "# Format video " + format->name + ". Disimpan dari Pengaturan > Template format; dicek setiap kali dipakai.\n";
    return write_text_file_atomic(paths.data_dir() / "formats" / (id + std::string(kYaml)),
                                  header + json_to_yaml(nlohmann::json(*format)));
}

Result<nlohmann::json> default_format_document(std::string_view id, std::span<const EmbeddedFile> defaults) {
    const std::string file_name = std::string(kFormatPrefix) + std::string(id) + std::string(kYaml);
    const auto builtin = find_embedded(defaults, file_name);
    if (!builtin) {
        return make_error(ErrorCode::NotFound, "Format \"" + std::string(id) + "\" bukan format bawaan.");
    }
    return yaml_to_json(*builtin, file_name);
}

Result<std::vector<VideoOutput>> project_outputs(const Paths& paths, const models::Project& project) {
    std::vector<VideoOutput> out;
    std::set<std::string> seen;
    std::vector<std::string> ids{project.format};
    ids.insert(ids.end(), project.extra_formats.begin(), project.extra_formats.end());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (!seen.insert(ids[i]).second) {
            continue;
        }
        auto format = load_format(paths, ids[i]);
        if (!format) {
            return tl::unexpected(format.error());
        }
        if (format->outputs <= 1) {
            out.push_back({ids[i], ids[i], 0, i == 0});
            continue;
        }
        for (int n = 1; n <= format->outputs; ++n) {
            out.push_back({std::format("{}-{}", ids[i], n), ids[i], n, i == 0 && n == 1});
        }
    }
    return out;
}

std::string format_of_output(std::string_view output_id) {
    const auto dash = output_id.rfind('-');
    if (dash == std::string_view::npos || dash + 1 == output_id.size()) {
        return std::string(output_id);
    }
    const auto tail = output_id.substr(dash + 1);
    if (!std::ranges::all_of(tail, [](char c) { return c >= '0' && c <= '9'; })) {
        return std::string(output_id);
    }
    return std::string(output_id.substr(0, dash));
}

double effective_target_s(const VideoFormat& format, double usable_footage_s) {
    const double by_footage = usable_footage_s * format.max_footage_use;
    return std::max(format.min_duration_s, std::min(format.target_duration_s, by_footage));
}

}  // namespace tc
