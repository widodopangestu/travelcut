#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/Error.hpp"
#include "core/FileLock.hpp"
#include "core/Paths.hpp"

namespace tc {

// ---------------------------------------------------------------- token

// <DATA>/server/token: 64 hex characters, made with a cryptographic random source on first use
// (file readable only by the user). `renew` makes a new one, so old links stop working.
Result<std::string> load_or_create_token(const Paths& paths, bool renew = false);

// Compares in constant time so the token cannot be guessed byte by byte.
bool token_equals(std::string_view a, std::string_view b);

// ---------------------------------------------------------------- access rules

struct AccessPolicy {
    bool lan{false};    // LAN mode: token required, HTTPS
    std::string token;  // required when lan
};

// What the server knows about a request before routing.
struct RequestFacts {
    std::string method;
    std::string path;
    std::string host;           // Host header
    std::string origin;         // Origin header, empty when absent
    std::string authorization;  // Authorization header
    std::string cookie_token;   // value of the tc_token cookie
    std::string query_token;    // ?token=
};

enum class AccessDecision {
    Allow,
    AllowAndSetCookie,  // valid ?token= link: remember it in a cookie
    RejectHost,         // 421: wrong Host (DNS rebinding)
    RejectOrigin,       // 403: request from another website (CSRF / WebSocket hijacking)
    RejectToken,        // 401: LAN mode without a valid token
};

// Paths that need no token: the CA certificate and the frontend's static files. Everything under
// /api, /ws and /media is protected.
bool is_public_path(std::string_view path);

// Local mode accepts only Host localhost/127.0.0.1/[::1] (any port); LAN mode accepts any Host
// but needs the token (header "Authorization: Bearer", cookie tc_token or ?token=). In both
// modes a request with an Origin header from another host is refused.
AccessDecision decide_access(const AccessPolicy& policy, const RequestFacts& request);

// "tc_token=<token>; Path=/; HttpOnly; Secure; SameSite=Strict; Max-Age=..."
std::string token_cookie(std::string_view token);

// ---------------------------------------------------------------- media files

// Maps "/media/<project>/<file inside work/<project>>" to a file on disk. Refuses ids that are
// not valid, "..", absolute paths, backslashes, hidden files and anything that resolves (also
// through symlinks) outside work/<project>/.
// "/media/_musik/<file>" serves a file directly inside music/library/ ("_musik" is never a
// valid project id).
inline constexpr std::string_view kMusicMediaFolder = "_musik";
// "/media/_brand/<file>" serves the channel's logo.png, end_screen.png, intro.* and outro.*
// from <DATA>/brand/ (never the fonts).
inline constexpr std::string_view kBrandMediaFolder = "_brand";
Result<std::filesystem::path> resolve_media_path(const Paths& paths, std::string_view url_path);

struct ByteRange {
    std::uint64_t offset{0};
    std::uint64_t length{0};
};

// One range of a "Range: bytes=..." header ("0-99", "100-", "-500"). nullopt: no or ignorable
// header (serve the whole file). ErrorCode::InvalidArgument: unsatisfiable (416).
Result<std::optional<ByteRange>> parse_byte_range(std::string_view header, std::uint64_t size);

// Content-Type for files served from /media and the frontend.
std::string mime_type(const std::filesystem::path& file);

// One travelcut-server per data folder: two would both run jobs and overwrite jobs.json.
// Waits up to `timeout` for a previous server that is still shutting down (stopping
// transcription on a CPU can take a minute); `on_wait` is called once while waiting.
Result<FileLock> acquire_server_lock(const Paths& paths, std::chrono::milliseconds timeout,
                                     const std::function<void()>& on_wait = {});

}  // namespace tc
