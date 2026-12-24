#include "core/Speech.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace tc {

namespace {

constexpr double kSilenceDb = -100.0;
constexpr double kNoisePercentile = 0.1;

bool has_word_char(std::string_view text) {
    return std::ranges::any_of(text, [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return std::isalnum(u) != 0 || u >= 0x80;  // NOLINT(readability-magic-numbers)
    });
}

std::string trim(std::string_view text) {
    std::size_t b = 0;
    std::size_t e = text.size();
    while (b < e && std::isspace(static_cast<unsigned char>(text[b])) != 0) {
        ++b;
    }
    while (e > b && std::isspace(static_cast<unsigned char>(text[e - 1])) != 0) {
        --e;
    }
    return std::string(text.substr(b, e - b));
}

}  // namespace

std::vector<SpeechRegion> detect_speech(std::span<const float> samples, const VadOptions& options) {
    const auto frame = static_cast<std::size_t>(std::max(1.0, options.frame_s * options.sample_rate));
    const std::size_t frames = samples.size() / frame;
    if (frames == 0) {
        return {};
    }
    std::vector<double> db(frames);
    for (std::size_t f = 0; f < frames; ++f) {
        double sum = 0.0;
        for (std::size_t i = f * frame; i < (f + 1) * frame; ++i) {
            sum += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
        }
        const double rms = std::sqrt(sum / static_cast<double>(frame));
        db[f] = rms > 0.0 ? std::max(kSilenceDb, 20.0 * std::log10(rms)) : kSilenceDb;  // NOLINT
    }
    auto sorted = db;
    const auto nth = static_cast<std::ptrdiff_t>(static_cast<double>(frames - 1) * kNoisePercentile);
    std::ranges::nth_element(sorted, sorted.begin() + nth);
    const double noise_floor = sorted[static_cast<std::size_t>(nth)];
    const double threshold =
        std::clamp(noise_floor + options.margin_db, options.min_threshold_db, options.max_threshold_db);

    // Frames above the threshold, grouped into runs.
    std::vector<SpeechRegion> runs;
    for (std::size_t f = 0; f < frames; ++f) {
        if (db[f] < threshold) {
            continue;
        }
        if (!runs.empty() && runs.back().end == f) {
            runs.back().end = f + 1;
        } else {
            runs.push_back({f, f + 1});
        }
    }
    const auto to_frames = [&](double s) {
        return static_cast<std::size_t>(std::llround(s * options.sample_rate / static_cast<double>(frame)));
    };
    const std::size_t merge_gap = to_frames(options.merge_gap_s);
    std::vector<SpeechRegion> merged;
    for (const auto& r : runs) {
        if (!merged.empty() && r.begin - merged.back().end <= merge_gap) {
            merged.back().end = r.end;
        } else {
            merged.push_back(r);
        }
    }
    const std::size_t min_len = std::max<std::size_t>(1, to_frames(options.min_speech_s));
    const std::size_t pad = to_frames(options.pad_s);
    std::vector<SpeechRegion> out;
    for (const auto& r : merged) {
        if (r.end - r.begin < min_len) {
            continue;
        }
        const std::size_t begin = (r.begin > pad ? r.begin - pad : 0) * frame;
        const std::size_t end = std::min(samples.size(), (r.end + pad) * frame);
        if (!out.empty() && begin <= out.back().end) {
            out.back().end = end;
        } else {
            out.push_back({begin, end});
        }
    }
    return out;
}

std::vector<models::Word> tokens_to_words(const std::vector<TokenPiece>& tokens) {
    std::vector<models::Word> words;
    std::vector<int> pieces;  // tokens per word, for the mean probability
    for (const auto& token : tokens) {
        if (token.text.empty() || token.text.starts_with("[_") || token.text.starts_with("<|")) {
            continue;
        }
        const bool starts_word = std::isspace(static_cast<unsigned char>(token.text.front())) != 0;
        const std::string text = trim(token.text);
        if (text.empty()) {
            continue;
        }
        const bool punctuation = !has_word_char(text);
        if (words.empty() || (starts_word && !punctuation)) {
            words.push_back(models::Word{token.start_s, token.end_s, text, token.probability});
            pieces.push_back(1);
            continue;
        }
        auto& word = words.back();
        word.text += text;
        word.end_s = std::max(word.end_s, token.end_s);
        if (!punctuation) {
            word.probability += token.probability;
            ++pieces.back();
        }
    }
    for (std::size_t i = 0; i < words.size(); ++i) {
        words[i].probability /= pieces[i];
    }
    return words;
}

namespace {

// Stock phrases whisper produces from non-speech audio (YouTube outros in its training data).
constexpr std::array kStockPhrases = {
    "terima kasih telah menonton",
    "terima kasih sudah menonton",
    "terima kasih telah menyaksikan",
    "terima kasih sudah menyaksikan",
    "terima kasih atas perhatiannya",
    "terima kasih",
    "jangan lupa like comment dan subscribe",
    "jangan lupa like dan subscribe",
    "jangan lupa subscribe",
    "jangan lupa like share dan subscribe",
    "jangan lupa like share comment dan subscribe",
    "jangan lupa like comment share dan subscribe",
    "channel ini",
    "selamat menikmati",
    "sampai jumpa di video berikutnya",
    "sampai jumpa di video selanjutnya",
    "selamat menonton",
    "thank you for watching",
    "thanks for watching",
    "thank you",
    "please subscribe",
    "like and subscribe",
    "subscribe to my channel",
};

constexpr double kZeroWordS = 0.02;    // a real word never lasts less than this
constexpr double kLongWordS = 2.5;     // nor longer than this
constexpr double kMinWordsPerS = 1.0;  // slower than this over several seconds is not speech
constexpr double kMinRateSpanS = 2.0;

std::vector<std::string> plain_words(const std::string& text) {
    std::vector<std::string> words;
    std::string current;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 0x80 || std::isalnum(c) != 0) {
            current += static_cast<char>(c < 0x80 ? std::tolower(c) : c);
        } else if (!current.empty()) {
            words.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty()) {
        words.push_back(std::move(current));
    }
    return words;
}

// True when the words are one or more stock phrases back to back.
bool only_stock_phrases(const std::vector<std::string>& words) {
    static const auto phrases = [] {
        std::vector<std::vector<std::string>> out;
        out.reserve(kStockPhrases.size());
        for (const char* p : kStockPhrases) {
            out.push_back(plain_words(p));
        }
        std::ranges::sort(out, [](const auto& a, const auto& b) { return a.size() > b.size(); });  // longest first
        return out;
    }();
    std::size_t at = 0;
    while (at < words.size()) {
        const auto match = std::ranges::find_if(phrases, [&](const auto& phrase) {
            return at + phrase.size() <= words.size() &&
                   std::equal(phrase.begin(), phrase.end(), words.begin() + static_cast<std::ptrdiff_t>(at));
        });
        if (match == phrases.end()) {
            return false;
        }
        at += match->size();
    }
    return !words.empty();
}

// True for whisper's description of a sound: the whole text sits in one pair of *..*, [..] or (..).
bool only_sound_description(const std::string& raw) {
    const std::string text = trim(raw);
    if (text.size() < 3) {
        return false;
    }
    const auto wrapped = [&](char open, char close) {
        return text.front() == open && text.find(close, 1) == text.size() - 1;
    };
    return wrapped('*', '*') || wrapped('[', ']') || wrapped('(', ')');
}

bool impossible_timing(const models::TranscriptSegment& segment) {
    const auto& words = segment.words;
    if (words.empty()) {
        return false;
    }
    std::size_t zero = 0;
    for (const auto& w : words) {
        const double length = w.end_s - w.start_s;
        if (length > kLongWordS) {
            return true;
        }
        if (length < kZeroWordS) {
            ++zero;
        }
    }
    if (zero * 2 >= words.size()) {
        return true;
    }
    const double span = segment.end_s - segment.start_s;
    return span >= kMinRateSpanS && static_cast<double>(words.size()) / span < kMinWordsPerS;
}

}  // namespace

bool looks_hallucinated(const models::TranscriptSegment& segment) {
    return only_sound_description(segment.text) ||
           (only_stock_phrases(plain_words(segment.text)) && impossible_timing(segment));
}

std::size_t drop_hallucinations(std::vector<models::TranscriptSegment>& segments) {
    return std::erase_if(segments, looks_hallucinated);
}

}  // namespace tc
