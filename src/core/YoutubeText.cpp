#include "core/YoutubeText.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

#include "core/MusicCatalog.hpp"
#include "core/ThumbnailPicker.hpp"

namespace tc {

std::string chapter_timestamp(double seconds) {
    const auto s = static_cast<long>(std::floor(std::max(0.0, seconds)));
    constexpr long kHour = 3600;
    constexpr long kMinute = 60;
    if (s >= kHour) {
        return std::format("{}:{:02}:{:02}", s / kHour, (s % kHour) / kMinute, s % kMinute);
    }
    return std::format("{}:{:02}", s / kMinute, s % kMinute);
}

ChapterResult make_chapters(const models::RenderInfo& render) {
    ChapterResult out;
    struct Span {
        double start;
        double end;
        std::string title;
    };
    std::vector<Span> spans;
    spans.reserve(render.sections.size());
    for (const auto& s : render.sections) {
        spans.push_back({s.start_s, s.end_s, s.chapter_title.empty() ? s.id : s.chapter_title});
    }
    // Merge chapters that are too short: into the previous one, or the next for the first.
    for (std::size_t i = 0; i < spans.size() && spans.size() > 1;) {
        const double next_start = i + 1 < spans.size() ? spans[i + 1].start : render.duration_s;
        if (next_start - spans[i].start >= kMinChapterSeconds) {
            ++i;
            continue;
        }
        out.warnings.push_back(std::format("Bab \"{}\" lebih pendek dari {:.0f} detik dan digabung ke bab di dekatnya.",
                                           spans[i].title, kMinChapterSeconds));
        if (i == 0) {
            spans[1].start = spans[0].start;
            spans.erase(spans.begin());
        } else {
            spans[i - 1].end = spans[i].end;
            spans.erase(spans.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    if (static_cast<int>(spans.size()) < kMinChapters) {
        out.warnings.push_back(
            std::format("Hanya ada {} bab; YouTube butuh minimal {} bab, jadi daftar chapter tidak "
                        "dibuat.",
                        spans.size(), kMinChapters));
        return out;
    }
    for (std::size_t i = 0; i < spans.size(); ++i) {
        out.chapters.push_back({i == 0 ? 0.0 : std::floor(spans[i].start), youtube_safe(spans[i].title)});
    }
    return out;
}

std::string music_credits(const models::MusicPlan& music, const models::MusicLibrary& library) {
    std::string out;
    std::set<std::string> seen;
    for (const auto& cue : music.cues) {
        if (!seen.insert(cue.track_id).second) {
            continue;
        }
        const auto t = std::ranges::find_if(library.tracks, [&](const auto& x) { return x.id == cue.track_id; });
        if (t == library.tracks.end()) {
            continue;
        }
        std::string line = t->credit;
        if (line.empty()) {
            line = t->title.empty() ? t->id : t->title;
            if (!t->artist.empty()) {
                line += " – " + t->artist;
            }
            std::string extra = source_label(*t);
            if (!t->license.empty()) {
                extra += (extra.empty() ? "" : ", ") + t->license;
            }
            if (!extra.empty()) {
                line += " (" + extra + ")";
            }
        }
        out += "- " + youtube_safe(line) + "\n";
    }
    return out;
}

std::string youtube_safe(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '<') {
            out += "(";
        } else if (c == '>') {
            out += ")";
        } else {
            out += c;
        }
    }
    return out;
}

std::vector<std::string> clean_tags(const std::vector<std::string>& tags) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    std::size_t total = 0;
    for (const auto& raw : tags) {
        std::string tag;
        for (const char c : raw) {
            if (c == '#' || c == '<' || c == '>' || c == ',' || c == '"') {
                continue;
            }
            tag += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        const auto first = tag.find_first_not_of(' ');
        const auto last = tag.find_last_not_of(' ');
        if (first == std::string::npos) {
            continue;
        }
        tag = tag.substr(first, last - first + 1);
        if (!seen.insert(tag).second) {
            continue;
        }
        const std::size_t cost = tag.size() + (out.empty() ? 0 : 1);  // the comma between tags
        if (total + cost > kMaxTagsChars) {
            break;
        }
        total += cost;
        out.push_back(tag);
    }
    return out;
}

std::string assemble_description(std::string_view text, const std::vector<models::Chapter>& chapters,
                                 std::string_view credits, std::string_view channel_name) {
    std::string out = youtube_safe(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) {
        out.pop_back();
    }
    if (!chapters.empty()) {
        out += "\n\nBab:\n";
        for (const auto& c : chapters) {
            out += chapter_timestamp(c.time_s) + " " + c.title + "\n";
        }
    }
    if (!credits.empty()) {
        out += std::string(chapters.empty() ? "\n\n" : "\n") + "Musik:\n" + std::string(credits);
    }
    if (!channel_name.empty()) {
        out += "\nTerima kasih sudah menonton " + youtube_safe(channel_name) +
               "! Subscribe untuk ide liburan keluarga berikutnya.\n";
    }
    if (out.size() > kMaxDescriptionChars) {
        out.resize(kMaxDescriptionChars);
    }
    return out;
}

std::string youtube_text_file(const models::YoutubeMetadata& meta) {
    std::string out = "PILIHAN JUDUL\n";
    for (std::size_t i = 0; i < meta.titles.size(); ++i) {
        out += std::format("{}. {} ({} karakter)\n", i + 1, meta.titles[i], utf8_length(meta.titles[i]));
    }
    out += "\nDESKRIPSI\n" + meta.description + "\n\nTAG\n";
    for (std::size_t i = 0; i < meta.tags.size(); ++i) {
        out += (i == 0 ? "" : ", ") + meta.tags[i];
    }
    out += "\n";
    if (!meta.warnings.empty()) {
        out += "\nCATATAN\n";
        for (const auto& w : meta.warnings) {
            out += "- " + w + "\n";
        }
    }
    return out;
}

}  // namespace tc
