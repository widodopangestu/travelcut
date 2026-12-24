#include <algorithm>
#include <cmath>
#include <system_error>
#include <thread>

#include <spdlog/spdlog.h>
#include <whisper.h>

#include "core/Speech.hpp"
#include "services/SpeechEngine.hpp"

namespace tc {

namespace fs = std::filesystem;

namespace {

constexpr double kCentiseconds = 0.01;

void whisper_log(enum ggml_log_level level, const char* text, void* /*user*/) {
    if (text == nullptr) {
        return;
    }
    std::string_view line(text);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
        line.remove_suffix(1);
    }
    if (line.empty()) {
        return;
    }
    if (level == GGML_LOG_LEVEL_ERROR) {
        spdlog::warn("whisper: {}", line);
    } else {
        spdlog::trace("whisper: {}", line);
    }
}

struct ContextDeleter {
    void operator()(whisper_context* ctx) const { whisper_free(ctx); }
};

class WhisperEngine final : public ISpeechEngine {
public:
    WhisperEngine(std::unique_ptr<whisper_context, ContextDeleter> ctx, std::string model)
        : ctx_(std::move(ctx)), model_(std::move(model)) {}

    [[nodiscard]] std::string model_name() const override { return model_; }

    Result<std::vector<models::TranscriptSegment>> transcribe(std::span<const float> samples,
                                                              const SpeechOptions& options,
                                                              const std::function<void(double)>& on_percent,
                                                              std::stop_token stop) override {
        whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
        params.language = options.language.c_str();
        params.translate = false;
        params.n_threads = options.threads > 0
                               ? options.threads
                               : static_cast<int>(std::max(1U, std::min(8U, std::thread::hardware_concurrency())));
        params.token_timestamps = true;
        params.print_progress = false;
        params.print_realtime = false;
        params.print_timestamps = false;
        params.print_special = false;
        params.suppress_blank = true;
        params.no_context = true;
        params.initial_prompt = options.initial_prompt.empty() ? nullptr : options.initial_prompt.c_str();

        struct Callbacks {
            const std::function<void(double)>* on_percent;
            std::stop_token* stop;
        } callbacks{&on_percent, &stop};
        params.abort_callback = [](void* user) -> bool {
            return static_cast<Callbacks*>(user)->stop->stop_requested();
        };
        params.abort_callback_user_data = &callbacks;
        params.progress_callback = [](whisper_context* /*ctx*/, whisper_state* /*state*/, int progress, void* user) {
            const auto* cb = static_cast<Callbacks*>(user);
            if (*cb->on_percent) {
                (*cb->on_percent)(static_cast<double>(progress));
            }
        };
        params.progress_callback_user_data = &callbacks;

        const int rc = whisper_full(ctx_.get(), params, samples.data(), static_cast<int>(samples.size()));
        if (stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Transkripsi dibatalkan.");
        }
        if (rc != 0) {
            return make_error(ErrorCode::Process, "whisper.cpp gagal mentranskripsi audio.",
                              "whisper_full returned " + std::to_string(rc));
        }

        std::vector<models::TranscriptSegment> segments;
        const int n_segments = whisper_full_n_segments(ctx_.get());
        const whisper_token eot = whisper_token_eot(ctx_.get());
        for (int s = 0; s < n_segments; ++s) {
            models::TranscriptSegment segment;
            segment.start_s = static_cast<double>(whisper_full_get_segment_t0(ctx_.get(), s)) * kCentiseconds;
            segment.end_s = static_cast<double>(whisper_full_get_segment_t1(ctx_.get(), s)) * kCentiseconds;
            std::vector<TokenPiece> tokens;
            const int n_tokens = whisper_full_n_tokens(ctx_.get(), s);
            for (int t = 0; t < n_tokens; ++t) {
                const whisper_token_data data = whisper_full_get_token_data(ctx_.get(), s, t);
                if (data.id >= eot) {
                    continue;  // special and timestamp tokens
                }
                const char* text = whisper_full_get_token_text(ctx_.get(), s, t);
                tokens.push_back(TokenPiece{text == nullptr ? "" : text, static_cast<double>(data.t0) * kCentiseconds,
                                            static_cast<double>(data.t1) * kCentiseconds, data.p});
            }
            segment.words = tokens_to_words(tokens);
            const char* text = whisper_full_get_segment_text(ctx_.get(), s);
            segment.text = text == nullptr ? "" : text;
            const auto first = segment.text.find_first_not_of(' ');
            segment.text = first == std::string::npos ? "" : segment.text.substr(first);
            if (!segment.text.empty()) {
                segments.push_back(std::move(segment));
            }
        }
        return segments;
    }

private:
    std::unique_ptr<whisper_context, ContextDeleter> ctx_;
    std::string model_;
};

}  // namespace

Result<std::unique_ptr<ISpeechEngine>> make_whisper_engine(const fs::path& model_file) {
    std::error_code ec;
    if (!fs::is_regular_file(model_file, ec)) {
        return make_error(ErrorCode::NotFound,
                          "Model whisper " + model_file.filename().string() + " tidak ada di " +
                              model_file.parent_path().string() +
                              ". Unduh modelnya (lihat docs/panduan/01-instalasi.md) lalu jalankan travelcut doctor.");
    }
    whisper_log_set(whisper_log, nullptr);
    whisper_context_params cparams = whisper_context_default_params();
    cparams.use_gpu = true;
    std::unique_ptr<whisper_context, ContextDeleter> ctx(
        whisper_init_from_file_with_params(model_file.string().c_str(), cparams));
    if (!ctx) {
        return make_error(
            ErrorCode::Parse,
            "Model whisper " + model_file.filename().string() +
                " tidak bisa dibuka; file mungkin rusak atau belum selesai diunduh. Unduh ulang modelnya.");
    }
    spdlog::debug("model whisper dimuat: {}", model_file.string());
    return std::unique_ptr<ISpeechEngine>(
        std::make_unique<WhisperEngine>(std::move(ctx), model_file.filename().string()));
}

}  // namespace tc
