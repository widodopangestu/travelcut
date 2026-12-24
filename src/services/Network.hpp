#pragma once

#include <string>
#include <vector>

namespace tc {

// IPv4 addresses of this computer on the local network (no loopback, no link-local 169.254.x),
// e.g. {"192.168.1.20"}. Under WSL2 this is the WSL address unless mirrored networking is on.
std::vector<std::string> lan_addresses();

// True when nothing listens on host:port yet (so the server can bind it).
bool port_free(const std::string& host, int port);

// The computer's name, e.g. "laptop-keluarga"; empty when unknown.
std::string host_name();

}  // namespace tc
