#include "services/NarrationAudio.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <fstream>

namespace fs = std::filesystem;

namespace tc {

namespace {

std::string num(double v) {
    auto s = std::format("{:.3f}", v);
    while (s.back() == '0') {
        s.pop_back();
    }
    if (s.back() == '.') {
        s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

std::string loudnorm(double target_lufs) {
    return "loudnorm=I=" + num(target_lufs) + ":TP=" + num(kNarrationTruePeak) + ":LRA=" + num(kNarrationLra);
}

}  // namespace

std::string narration_base_filter() {
    return "aformat=channel_layouts=mono,aresample=" + std::to_string(kAudioRate) + ",highpass=f=80";
}

std::vector<std::string> noise_floor_args(const ToolsConfig& tools, const fs::path& raw) {
    return {
        tools.ffmpeg,
        "-hide_banner",
        "-nostdin",
        "-i",
        raw.string(),
        "-vn",
        "-sn",
        "-dn",
        "-af",
        narration_base_filter() + ",astats=length=0.05:measure_overall=RMS_trough+RMS_level:measure_perchannel=none",
        "-f",
        "null",
        "-"};
}

namespace {

std::optional<double> astats_value(std::string_view log, std::string_view key) {
    const auto at = log.rfind(key);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }
    auto rest = log.substr(at + key.size());
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    double value = 0.0;
    const auto [ptr, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), value);
    if (ec != std::errc{} || !std::isfinite(value)) {
        return std::nullopt;  // "-inf": digital silence somewhere, nothing to learn from
    }
    return value;
}

}  // namespace

std::optional<double> parse_noise_floor(std::string_view log) {
    auto trough = astats_value(log, "RMS trough dB:");
    if (!trough) {
        trough = astats_value(log, "RMS through dB:");  // spelling used by ffmpeg 9
    }
    const auto level = astats_value(log, "RMS level dB:");
    if (!trough || !level || *level - *trough < kMinQuietGapDb) {
        return std::nullopt;
    }
    return trough;
}

std::string narration_clean_filter(models::NoiseFilter filter, const std::string& rnnoise_model,
                                   double noise_floor_db) {
    constexpr double kAboveTrough = 1.5;  // just over the quietest moment: hiss goes, speech stays
    constexpr double kMinFloor = -80.0;   // afftdn's range
    constexpr double kMaxFloor = -20.0;
    std::string chain = narration_base_filter();
    switch (filter) {
    case models::NoiseFilter::Afftdn:
        chain += ",afftdn=nr=15:nf=" + num(std::clamp(std::round(noise_floor_db + kAboveTrough), kMinFloor, kMaxFloor));
        break;
    case models::NoiseFilter::Arnndn:
        chain += ",arnndn=m=" + rnnoise_model;
        break;
    case models::NoiseFilter::None:
        break;
    }
    return chain;
}

std::vector<std::string> narration_measure_args(const ToolsConfig& tools, const fs::path& raw,
                                                const std::string& clean_filter, double target_lufs) {
    return {tools.ffmpeg, "-hide_banner",
            "-nostdin",   "-i",
            raw.string(), "-vn",
            "-sn",        "-dn",
            "-af",        clean_filter + "," + loudnorm(target_lufs) + ":print_format=json",
            "-f",         "null",
            "-"};
}

std::vector<std::string> narration_apply_args(const ToolsConfig& tools, const fs::path& raw,
                                              const std::string& clean_filter, double target_lufs,
                                              const LoudnormMeasurement& m, const fs::path& output) {
    const std::string apply = loudnorm(target_lufs) + ":measured_I=" + num(m.input_i) +
                              ":measured_TP=" + num(m.input_tp) + ":measured_LRA=" + num(m.input_lra) +
                              ":measured_thresh=" + num(m.input_thresh) + ":offset=" + num(m.target_offset) +
                              ":linear=true:print_format=json";
    return {tools.ffmpeg,
            "-hide_banner",
            "-nostdin",
            "-y",
            "-i",
            raw.string(),
            "-vn",
            "-sn",
            "-dn",
            "-af",
            clean_filter + "," + apply + ",aresample=" + std::to_string(kAudioRate),
            "-ac",
            "1",
            "-c:a",
            "pcm_s16le",
            "-map_metadata",
            "-1",
            "-f",
            "wav",
            output.string()};
}

Result<double> wav_duration(const fs::path& wav) {
    std::ifstream in(wav, std::ios::binary);
    const auto bad = [&wav] {
        return make_error(ErrorCode::Parse, "File " + wav.filename().string() + " bukan file WAV yang bisa dibaca.");
    };
    std::array<char, 12> riff{};  // NOLINT(readability-magic-numbers)
    const std::string_view header(riff.data(), riff.size());
    if (!in.read(riff.data(), riff.size()) || header.substr(0, 4) != "RIFF" ||
        header.substr(8, 4) != "WAVE") {  // NOLINT(readability-magic-numbers)
        return bad();
    }
    // Little-endian 32-bit value at `at` in a byte buffer read as chars.
    const auto u32 = [](const auto& buffer, std::size_t at) {
        std::uint32_t v = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            v |= static_cast<std::uint32_t>(static_cast<unsigned char>(buffer.at(at + i))) << (8U * i);
        }
        return v;
    };
    std::uint32_t byte_rate = 0;
    std::array<char, 8> head{};  // NOLINT(readability-magic-numbers)
    while (in.read(head.data(), head.size())) {
        const std::string_view id(head.data(), 4);
        const std::uint32_t size = u32(head, 4);
        const auto padded = static_cast<std::streamoff>(size) + static_cast<std::streamoff>(size % 2);
        if (id == "fmt ") {
            std::array<char, 16> fmt{};  // NOLINT(readability-magic-numbers)
            if (size < fmt.size() || !in.read(fmt.data(), fmt.size())) {
                return bad();
            }
            byte_rate = u32(fmt, 8);  // NOLINT(readability-magic-numbers)
            in.seekg(padded - static_cast<std::streamoff>(fmt.size()), std::ios::cur);
        } else if (id == "data") {
            if (byte_rate == 0) {
                return bad();
            }
            return static_cast<double>(size) / byte_rate;
        } else {
            in.seekg(padded, std::ios::cur);
        }
    }
    return bad();
}

std::vector<std::string> speech_level_args(const ToolsConfig& tools, const fs::path& source, double start_s,
                                           double duration_s) {
    return {tools.ffmpeg,
            "-hide_banner",
            "-nostdin",
            "-ss",
            num(start_s),
            "-t",
            num(duration_s),
            "-i",
            source.string(),
            "-vn",
            "-sn",
            "-dn",
            "-af",
            "loudnorm=I=" + num(kTargetLufs) + ":TP=" + num(kTargetTruePeak) + ":print_format=json",
            "-f",
            "null",
            "-"};
}

}  // namespace tc
