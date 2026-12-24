#include "services/GpuScheduler.hpp"

namespace tc {

Result<GpuSlot> GpuScheduler::acquire(std::string_view job, spdlog::logger& log, const std::stop_token& stop) {
    GpuSlot slot;
    slot.local = std::unique_lock(mutex_);
    if (lock_file_) {
        auto shared = FileLock::lock(*lock_file_, stop, [&] {
            log.info("GPU sedang dipakai program TravelCut lain; {} menunggu giliran.", job);
        });
        if (!shared) {
            return tl::unexpected(shared.error());
        }
        slot.shared = std::move(*shared);
    }
    if (releaser_ != nullptr) {
        auto released = releaser_->release_models();
        if (!released) {
            log.debug("Model Ollama tidak dilepas sebelum {}: {}", job, released.error().message);
        } else if (!released->empty()) {
            std::string names;
            for (const auto& n : *released) {
                names += (names.empty() ? "" : ", ") + n;
            }
            log.info("Model Ollama dilepas dari memori sebelum {}: {}", job, names);
        }
    }
    return slot;
}

}  // namespace tc
