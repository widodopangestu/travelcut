#include "core/ClipOrder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <system_error>
#include <vector>

#include "core/Document.hpp"
#include "core/ProjectStore.hpp"
#include "core/TimeUtil.hpp"

namespace tc {

std::string device_name(const std::optional<std::string>& make, const std::optional<std::string>& model,
                        std::string_view extension) {
    std::string name;
    if (model) {
        name = *model;
        if (make && !model->starts_with(*make)) {
            name = *make + " " + *model;
        }
    } else if (make) {
        name = *make;
    }
    if (name.empty()) {
        std::string ext(extension);
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return "Kamera tanpa nama (" + ext + ")";
    }
    return name;
}

std::string clip_id_for(std::string_view source_path) {
    // FNV-1a 64-bit; the readable prefix helps when reading JSON by hand.
    constexpr std::uint64_t kOffset = 14695981039346656037ULL;
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    std::uint64_t hash = kOffset;
    for (const unsigned char c : source_path) {
        hash ^= c;
        hash *= kPrime;
    }
    const std::string stem = std::filesystem::path(std::string(source_path)).stem().string();
    std::string slug;
    for (const unsigned char c : stem) {
        if (std::isalnum(c) != 0) {
            slug += static_cast<char>(std::tolower(c));
        } else if (!slug.empty() && slug.back() != '-') {
            slug += '-';
        }
        if (slug.size() >= 24) {  // NOLINT(readability-magic-numbers)
            break;
        }
    }
    while (!slug.empty() && slug.back() == '-') {
        slug.pop_back();
    }
    if (slug.empty()) {
        slug = "klip";
    }
    return std::format("{}-{:08x}", slug, static_cast<std::uint32_t>(hash ^ (hash >> 32U)));  // NOLINT
}

void apply_clock_offsets(models::ClipList& clips, const std::map<std::string, double>& offsets_s) {
    struct Key {
        std::optional<std::int64_t> time;
        std::string name;
    };
    std::map<std::string, Key> keys;
    for (auto& clip : clips.clips) {
        clip.recorded_at_corrected.reset();
        std::optional<std::int64_t> t;
        if (clip.recorded_at) {
            t = timestamp_to_unix(*clip.recorded_at);
        }
        if (t) {
            const auto it = offsets_s.find(clip.device);
            const double offset = it == offsets_s.end() ? 0.0 : it->second;
            *t += static_cast<std::int64_t>(std::llround(offset));
            clip.recorded_at_corrected = unix_to_timestamp(*t);
        }
        keys[clip.id] = Key{t, std::filesystem::path(clip.source_path).filename().string()};
    }
    std::ranges::stable_sort(clips.clips, [&](const models::Clip& a, const models::Clip& b) {
        const auto& ka = keys.at(a.id);
        const auto& kb = keys.at(b.id);
        if (ka.time.has_value() != kb.time.has_value()) {
            return ka.time.has_value();
        }
        if (ka.time && kb.time && *ka.time != *kb.time) {
            return *ka.time < *kb.time;
        }
        return ka.name < kb.name;
    });
}

Result<double> offset_from_matching_moment(const models::ClipList& clips, std::string_view clip_a, double t_a,
                                           std::string_view clip_b, double t_b,
                                           const std::map<std::string, double>& offsets_s) {
    const auto find = [&](std::string_view id) -> const models::Clip* {
        const auto it = std::ranges::find_if(clips.clips, [&](const models::Clip& c) { return c.id == id; });
        return it == clips.clips.end() ? nullptr : &*it;
    };
    const auto* a = find(clip_a);
    const auto* b = find(clip_b);
    if (a == nullptr || b == nullptr) {
        return make_error(ErrorCode::NotFound, "Klip \"" + std::string(a == nullptr ? clip_a : clip_b) +
                                                   "\" tidak ada di clips.json. Lihat daftar dengan travelcut clock "
                                                   "<proyek>.");
    }
    if (a->device == b->device) {
        return make_error(ErrorCode::InvalidArgument, "Kedua klip berasal dari perangkat yang sama (" + a->device +
                                                          "); pilih klip dari dua kamera berbeda.");
    }
    if (!a->recorded_at || !b->recorded_at) {
        return make_error(ErrorCode::InvalidArgument,
                          "Salah satu klip tidak punya waktu rekam, jadi selisih jam tidak bisa dihitung.");
    }
    const auto ta = timestamp_to_unix(*a->recorded_at);
    const auto tb = timestamp_to_unix(*b->recorded_at);
    if (!ta || !tb) {
        return make_error(ErrorCode::Parse, "Waktu rekam klip tidak terbaca.");
    }
    const auto offset_of = [&](const std::string& device) {
        const auto it = offsets_s.find(device);
        return it == offsets_s.end() ? 0.0 : it->second;
    };
    // Real time of the shared moment according to camera a (already corrected):
    const double moment = static_cast<double>(*ta) + offset_of(a->device) + t_a;
    // Camera b must satisfy: tb + offset_b + t_b == moment.
    return std::round(moment - static_cast<double>(*tb) - t_b);
}

std::optional<double> parse_clock_offset(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    double sign = 1.0;
    if (text.front() == '+' || text.front() == '-') {
        sign = text.front() == '-' ? -1.0 : 1.0;
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return std::nullopt;
    }
    std::vector<double> parts;
    std::size_t start = 0;
    while (true) {
        const auto colon = text.find(':', start);
        const auto piece = text.substr(start, colon == std::string_view::npos ? std::string_view::npos : colon - start);
        if (piece.empty() || !std::ranges::all_of(piece, [](char c) {
                return std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '.';
            })) {
            return std::nullopt;
        }
        try {
            parts.push_back(std::stod(std::string(piece)));
        } catch (const std::exception&) {
            return std::nullopt;
        }
        if (colon == std::string_view::npos) {
            break;
        }
        start = colon + 1;
    }
    if (parts.size() > 3) {
        return std::nullopt;
    }
    if (parts.size() == 1) {
        return sign * parts[0];
    }
    for (std::size_t i = 1; i < parts.size(); ++i) {
        if (parts[i] >= 60.0) {  // NOLINT(readability-magic-numbers)
            return std::nullopt;
        }
    }
    double seconds = parts[0] * 3600.0 + parts[1] * 60.0;  // NOLINT(readability-magic-numbers)
    if (parts.size() == 3) {
        seconds += parts[2];
    }
    return sign * seconds;
}

std::string format_clock_offset(double seconds) {
    const auto total = std::llround(std::abs(seconds));
    return std::format("{}{}:{:02}:{:02}", seconds < 0 ? '-' : '+', total / 3600, (total / 60) % 60,  // NOLINT
                       total % 60);                                                                   // NOLINT
}

Result<models::ClipList> set_camera_offset(const Paths& paths, const std::string& project, const std::string& device,
                                           double seconds) {
    auto loaded = load_project(paths, project);
    if (!loaded) {
        return tl::unexpected(loaded.error());
    }
    if (std::abs(seconds) < 0.5) {  // NOLINT(readability-magic-numbers)
        loaded->camera_offsets_s.erase(device);
    } else {
        loaded->camera_offsets_s[device] = std::round(seconds);
    }
    const auto file = paths.project_file(project, models::DocumentTraits<models::ClipList>::file_name);
    models::ClipList clips;
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        auto existing = load_document<models::ClipList>(file);
        if (!existing) {
            return tl::unexpected(existing.error());
        }
        clips = std::move(*existing);
        apply_clock_offsets(clips, loaded->camera_offsets_s);
        if (auto saved = save_document(file, clips); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    if (auto saved = save_project(paths, *loaded); !saved) {
        return tl::unexpected(saved.error());
    }
    return clips;
}

}  // namespace tc
