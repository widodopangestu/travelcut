#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "core/Models.hpp"

namespace tc {

inline constexpr int kSpeechSampleRate = 16000;

// A stretch of audio that probably contains speech, in samples.
struct SpeechRegion {
    std::size_t begin{0};
    std::size_t end{0};
};

struct VadOptions {
    int sample_rate{kSpeechSampleRate};
    double frame_s{0.03};
    double min_speech_s{0.25};  // shorter bursts (a clap, a wave) are ignored
    double merge_gap_s{1.0};    // pauses shorter than this stay in one region
    double pad_s{0.3};          // kept before and after each region
    double margin_db{10.0};     // above the noise floor
    double min_threshold_db{-50.0};
    double max_threshold_db{-35.0};  // so a clip that is speech from start to end is not skipped
};

// Energy-based voice activity detection: frames louder than the clip's noise floor plus a
// margin count as speech. Cheap and model-free; whisper.cpp then only sees those regions,
// which skips silence and reduces hallucinated text.
std::vector<SpeechRegion> detect_speech(std::span<const float> samples, const VadOptions& options = {});

// One piece of whisper.cpp output.
struct TokenPiece {
    std::string text;
    double start_s{0.0};
    double end_s{0.0};
    double probability{0.0};
};

// Joins sub-word tokens into words: a token starting with a space begins a new word, and
// punctuation-only tokens stick to the previous word. Special tokens ("[_TT_..]", "<|..|>")
// are dropped.
std::vector<models::Word> tokens_to_words(const std::vector<TokenPiece>& tokens);

}  // namespace tc
