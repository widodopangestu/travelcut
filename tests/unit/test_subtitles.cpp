#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/Subtitles.hpp"

using namespace tc;
using Catch::Approx;

namespace {

models::TranscriptSegment segment(double start, double end, const std::string& text, bool with_words) {
    models::TranscriptSegment s;
    s.start_s = start;
    s.end_s = end;
    s.text = text;
    if (with_words) {
        std::vector<std::string> parts;
        std::size_t pos = 0;
        while (pos < text.size()) {
            auto sp = text.find(' ', pos);
            if (sp == std::string::npos) {
                sp = text.size();
            }
            parts.push_back(text.substr(pos, sp - pos));
            pos = sp + 1;
        }
        const double step = (end - start) / static_cast<double>(parts.size());
        for (std::size_t i = 0; i < parts.size(); ++i) {
            s.words.push_back(models::Word{start + step * static_cast<double>(i),
                                           start + step * static_cast<double>(i + 1), parts[i], 0.9});
        }
    }
    return s;
}

}  // namespace

TEST_CASE("SRT timestamps", "[srt]") {
    CHECK(srt_timestamp(0.0) == "00:00:00,000");
    CHECK(srt_timestamp(1.2345) == "00:00:01,235");
    CHECK(srt_timestamp(61.0) == "00:01:01,000");
    CHECK(srt_timestamp(3723.004) == "01:02:03,004");
    CHECK(srt_timestamp(-1.0) == "00:00:00,000");
}

TEST_CASE("SRT text format", "[srt]") {
    const std::vector<SubtitleCue> cues = {{0.5, 2.0, "Selamat pagi!"}, {2.5, 4.0, "Kita sampai\ndi pantai."}};
    CHECK(to_srt(cues) ==
          "1\n00:00:00,500 --> 00:00:02,000\nSelamat pagi!\n\n"
          "2\n00:00:02,500 --> 00:00:04,000\nKita sampai\ndi pantai.\n\n");
    CHECK(to_srt({}).empty());
}

TEST_CASE("short segments become one cue each", "[srt]") {
    const auto cues = make_cues({segment(1.0, 2.5, "Halo semua!", true), segment(3.0, 4.0, "Ayo berenang.", false)},
                                SubtitleOptions{});
    REQUIRE(cues.size() == 2);
    CHECK(cues[0].text == "Halo semua!");
    CHECK(cues[0].start_s == Approx(1.0));
    CHECK(cues[0].end_s == Approx(2.5));
    CHECK(cues[1].text == "Ayo berenang.");
}

TEST_CASE("long segments wrap at 42 characters and two lines", "[srt]") {
    const std::string text =
        "hari ini kita berangkat pagi sekali ke pantai yang airnya jernih dan ombaknya tenang sekali "
        "jadi anak anak bisa bermain pasir sampai sore";
    for (const bool with_words : {true, false}) {
        INFO("with_words=" << with_words);
        const auto cues = make_cues({segment(0.0, 20.0, text, with_words)}, SubtitleOptions{42, 2, 30.0, 0.8});
        REQUIRE(cues.size() >= 2);
        std::string joined;
        for (const auto& cue : cues) {
            std::size_t lines = 1;
            std::size_t line_len = 0;
            for (const char c : cue.text) {
                if (c == '\n') {
                    ++lines;
                    line_len = 0;
                } else {
                    ++line_len;
                    CHECK(line_len <= 42);
                }
            }
            CHECK(lines <= 2);
            CHECK(cue.end_s > cue.start_s);
            joined += (joined.empty() ? "" : " ") + cue.text;
        }
        for (auto& c : joined) {
            if (c == '\n') {
                c = ' ';
            }
        }
        CHECK(joined == text);  // no word lost or split
        for (std::size_t i = 1; i < cues.size(); ++i) {
            CHECK(cues[i].start_s >= cues[i - 1].end_s - 1e-9);
        }
    }
}

TEST_CASE("cues are split when they would stay on screen too long", "[srt]") {
    const auto cues =
        make_cues({segment(0.0, 12.0, "satu dua tiga empat lima enam", true)}, SubtitleOptions{42, 2, 4.0});
    REQUIRE(cues.size() == 3);
    CHECK(cues[0].text == "satu dua");
}

TEST_CASE("minimum duration without overlapping the next cue", "[srt]") {
    const auto cues =
        make_cues({segment(1.0, 1.2, "Ya!", true), segment(1.5, 3.0, "Ayo.", true), segment(5.0, 5.1, "Wah", true)},
                  SubtitleOptions{});
    REQUIRE(cues.size() == 3);
    CHECK(cues[0].end_s == Approx(1.5));  // stretched, but stops at the next cue
    CHECK(cues[2].end_s == Approx(5.8));  // stretched to 0.8 s
}

TEST_CASE("UTF-8 characters count once", "[srt]") {
    const std::string text = "émé émé émé émé émé émé émé émé émé émé";  // 39 visible characters
    const auto cues = make_cues({segment(0, 3, text, true)}, SubtitleOptions{39, 1});
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].text == text);
}
