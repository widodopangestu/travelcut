#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "core/Config.hpp"
#include "core/Paths.hpp"

namespace tc::server {

struct ServerOptions {
    std::optional<int> port;                       // overrides server.port
    std::optional<bool> lan;                       // overrides server.lan
    bool renew_token{false};                       // --token-baru
    std::optional<std::filesystem::path> web_dir;  // frontend build folder instead of the embedded one
    bool verbose{false};
};

// Runs travelcut-server until SIGINT/SIGTERM. Returns the exit code.
int run_server(const Paths& paths, const Config& config, const ServerOptions& options);

}  // namespace tc::server
