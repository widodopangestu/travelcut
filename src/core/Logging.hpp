#pragma once

#include <filesystem>
#include <memory>
#include <string_view>

#include <spdlog/logger.h>

#include "core/Paths.hpp"

namespace tc {

// Console (stderr) + <DATA>/logs/travelcut.log as the default logger. --verbose shows debug
// lines, including every external command that is run.
void init_logging(bool verbose, const std::filesystem::path& global_log_file);

// Logger for one project: work/<project>/logs/travelcut.log plus the console.
std::shared_ptr<spdlog::logger> project_logger(const Paths& paths, std::string_view project);

}  // namespace tc
