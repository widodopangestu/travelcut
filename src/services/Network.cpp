#include "services/Network.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <iphlpapi.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <vector>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace tc {

namespace {

bool usable(const std::string& ip) {
    return !ip.starts_with("127.") && !ip.starts_with("169.254.") && ip != "0.0.0.0";
}

}  // namespace

std::vector<std::string> lan_addresses() {
    std::vector<std::string> out;
#if defined(_WIN32)
    ULONG size = 15000;  // NOLINT(readability-magic-numbers): recommended start size
    std::vector<unsigned char> buffer(size);
    auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());  // NOLINT
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST, nullptr, adapters, &size) ==
        ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());  // NOLINT
    }
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST, nullptr, adapters, &size) ==
        NO_ERROR) {
        for (auto* a = adapters; a != nullptr; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
                continue;
            }
            for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next) {
                std::array<char, INET_ADDRSTRLEN> text{};
                const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);  // NOLINT
                if (inet_ntop(AF_INET, &sin->sin_addr, text.data(), text.size()) != nullptr) {
                    out.emplace_back(text.data());
                }
            }
        }
    }
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (const ifaddrs* a = list; a != nullptr; a = a->ifa_next) {
            if (a->ifa_addr == nullptr || a->ifa_addr->sa_family != AF_INET || (a->ifa_flags & IFF_UP) == 0 ||
                (a->ifa_flags & IFF_LOOPBACK) != 0) {
                continue;
            }
            std::array<char, INET_ADDRSTRLEN> text{};
            const auto* sin = reinterpret_cast<const sockaddr_in*>(a->ifa_addr);  // NOLINT
            if (inet_ntop(AF_INET, &sin->sin_addr, text.data(), text.size()) != nullptr) {
                out.emplace_back(text.data());
            }
        }
        freeifaddrs(list);
    }
#endif
    std::erase_if(out, [](const std::string& ip) { return !usable(ip); });
    std::ranges::sort(out);
    const auto [first, last] = std::ranges::unique(out);
    out.erase(first, last);
    return out;
}

bool port_free(const std::string& host, int port) {
#if defined(_WIN32)
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    const SOCKET fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == INVALID_SOCKET) {
        return true;
    }
#else
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return true;
    }
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port));
    inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
#if !defined(_WIN32)
    int yes = 1;  // like the server: TIME_WAIT sockets of an earlier run do not count
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    const bool ok = bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0;  // NOLINT
#if defined(_WIN32)
    closesocket(fd);
#else
    close(fd);
#endif
    return ok;
}

std::string host_name() {
    std::array<char, 256> name{};  // NOLINT(readability-magic-numbers)
    if (gethostname(name.data(), static_cast<int>(name.size() - 1)) != 0) {
        return {};
    }
    return {name.data()};
}

}  // namespace tc
