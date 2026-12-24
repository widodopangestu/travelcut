#pragma once

#include <string>
#include <vector>

#include "core/Models.hpp"

namespace tc {

constexpr int kThumbnailCount = 3;

struct ThumbnailFrame {
    std::string clip_id;
    double time_s{0.0};
    double score{0.0};
    std::string section_id;
};

// The best frames among the footage used in the edit plan: keyframes of scenes inside the
// segments, scored by beauty + family + moment (starred scenes count extra); blurry keyframes
// and scenes with major problems are skipped. Different story sections first, then different
// clips. Segments without analysed scenes offer their middle frame with score 0.
std::vector<ThumbnailFrame> pick_thumbnail_frames(const models::EditPlan& plan, const models::SceneList* scenes,
                                                  int count = kThumbnailCount);

// Number of characters (UTF-8 code points), as YouTube counts them.
std::size_t utf8_length(std::string_view text);

// Upper-case ASCII letters; other characters unchanged.
std::string upper_ascii(std::string_view text);

// The first `max_words` words of `text`.
std::string limit_words(std::string_view text, int max_words);

}  // namespace tc
