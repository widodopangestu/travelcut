#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/Models.hpp"

namespace tc {

constexpr double kMinChapterSeconds = 10.0;  // YouTube ignores chapter lists with shorter chapters
constexpr int kMinChapters = 3;
constexpr std::size_t kMaxTagsChars = 500;  // YouTube's limit for all tags together
constexpr std::size_t kMaxDescriptionChars = 5000;
constexpr std::size_t kMaxTitleChars = 100;

// "0:00", "12:05", "1:02:03"
std::string chapter_timestamp(double seconds);

struct ChapterResult {
    std::vector<models::Chapter> chapters;  // empty when YouTube would not accept them
    std::vector<std::string> warnings;
};

// Chapters from the rendered sections: the first at 0:00, sections shorter than 10 s merged
// into the one before (or after, for the first). Fewer than 3 chapters: none, with a warning.
ChapterResult make_chapters(const models::RenderInfo& render);

// One credit line per song, in the order they play: the library's credit text, otherwise
// "<title> – <artist> (<source>, <license>)".
std::string music_credits(const models::MusicPlan& music, const models::MusicLibrary& library);

// YouTube refuses '<' and '>' in titles and descriptions.
std::string youtube_safe(std::string_view text);

// Lower-case, without '#', '<', '>', ',' and duplicates; stops before 500 characters in total.
std::vector<std::string> clean_tags(const std::vector<std::string>& tags);

// The full description: the text, the chapter list, the music credits, then the channel line.
std::string assemble_description(std::string_view text, const std::vector<models::Chapter>& chapters,
                                 std::string_view credits, std::string_view channel_name);

// youtube.txt: everything ready to copy into YouTube Studio.
std::string youtube_text_file(const models::YoutubeMetadata& meta);

}  // namespace tc
