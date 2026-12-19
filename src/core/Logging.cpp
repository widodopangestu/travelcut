#include "core/Logging.hpp"

#include <string>
#include <system_error>
#include <vector>

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace tc {

namespace {

constexpr std::size_t kMaxLogBytes = std::size_t{5} * 1024U * 1024U;
constexpr std::size_t kMaxLogFiles = 3;

std::vector<spdlog::sink_ptr> make_sinks(const std::filesystem::path& file) {
    std::vector<spdlog::sink_ptr> sinks;
    auto console = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
    console->set_pattern("%^%l%$: %v");
    console->set_level(spdlog::default_logger()->level());
    sinks.push_back(console);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (!ec) {
        try {
            auto rotating =
                std::make_shared<spdlog::sinks::rotating_file_sink_mt>(file.string(), kMaxLogBytes, kMaxLogFiles);
            rotating->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
            rotating->set_level(spdlog::level::debug);
            sinks.push_back(rotating);
        } catch (const spdlog::spdlog_ex& e) {
            // Logging to file is best effort; the console still works.
            spdlog::warn("Log tidak bisa ditulis ke {}: {}", file.string(), e.what());
        }
    }
    return sinks;
}

}  // namespace

void init_logging(bool verbose, const std::filesystem::path& global_log_file) {
    spdlog::set_level(verbose ? spdlog::level::debug : spdlog::level::info);
    auto sinks = make_sinks(global_log_file);
    sinks.front()->set_level(verbose ? spdlog::level::debug : spdlog::level::warn);
    auto logger = std::make_shared<spdlog::logger>("travelcut", sinks.begin(), sinks.end());
    logger->set_level(spdlog::level::debug);
    // Write every line at once: travelcut-server runs for hours and the GUI reads the log files
    // while a job runs (volume is low, a few lines per second at most).
    logger->flush_on(spdlog::level::debug);
    spdlog::set_default_logger(logger);
}

std::shared_ptr<spdlog::logger> project_logger(const Paths& paths, std::string_view project) {
    const std::string name = "project:" + std::string(project);
    if (auto existing = spdlog::get(name)) {
        return existing;
    }
    auto sinks = make_sinks(paths.project_logs_dir(project) / "travelcut.log");
    auto logger = std::make_shared<spdlog::logger>(name, sinks.begin(), sinks.end());
    logger->set_level(spdlog::level::debug);
    logger->flush_on(spdlog::level::debug);
    spdlog::register_logger(logger);
    return logger;
}

}  // namespace tc
