#include "services/GpuScheduler.hpp"

namespace tc {

std::unique_lock<std::mutex> GpuScheduler::acquire(std::string_view job, spdlog::logger& log) {
    std::unique_lock lock(mutex_);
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
    return lock;
}

}  // namespace tc
