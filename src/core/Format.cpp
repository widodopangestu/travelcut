#include "core/Format.hpp"

#include <algorithm>
#include <cmath>

#include "core/JsonFile.hpp"
#include "core/Schema.hpp"
#include "core/Yaml.hpp"

namespace tc {

namespace {
constexpr double kShareTolerance = 0.01;
}  // namespace

const FormatSection* VideoFormat::section(std::string_view section_id) const {
    const auto it = std::ranges::find_if(sections, [&](const FormatSection& s) { return s.id == section_id; });
    return it == sections.end() ? nullptr : &*it;
}

Result<VideoFormat> load_format(const Paths& paths, std::string_view id, std::span<const EmbeddedFile> defaults) {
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
    } else {
        return make_error(ErrorCode::NotFound, "Format video \"" + std::string(id) + "\" tidak dikenal. Buat file " +
                                                   user_file.string() + " atau pilih format lain di project.json.");
    }
    auto json = yaml_to_json(text, label);
    if (!json) {
        return tl::unexpected(json.error());
    }
    if (auto valid = SchemaRegistry::builtin().validate("format", *json, label); !valid) {
        return tl::unexpected(valid.error());
    }
    auto format = json->get<VideoFormat>();
    double total = 0.0;
    for (const auto& s : format.sections) {
        total += s.share;
    }
    if (std::abs(total - 1.0) > kShareTolerance) {
        return make_error(ErrorCode::Validation, "Jumlah porsi (share) semua bagian di " + label +
                                                     " harus 1, sekarang " + std::to_string(total) + ".");
    }
    return format;
}

double effective_target_s(const VideoFormat& format, double usable_footage_s) {
    const double by_footage = usable_footage_s * format.max_footage_use;
    return std::max(format.min_duration_s, std::min(format.target_duration_s, by_footage));
}

}  // namespace tc
