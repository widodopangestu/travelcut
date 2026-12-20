#include "app/ServerSecurity.hpp"

#include <thread>

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <fstream>
#include <map>

#include <openssl/rand.h>

#include "core/JsonFile.hpp"
#include "core/ProjectStore.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::size_t kTokenBytes = 32;
constexpr std::string_view kBearer = "Bearer ";
constexpr int kCookieMaxAgeDays = 365;
constexpr int kSecondsPerDay = 86400;

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// "Host: 127.0.0.1:8080" -> "127.0.0.1"; "[::1]:8080" -> "[::1]"
std::string host_name(std::string_view host) {
    if (host.starts_with('[')) {
        const auto end = host.find(']');
        return lower(host.substr(0, end == std::string_view::npos ? host.size() : end + 1));
    }
    return lower(host.substr(0, host.find(':')));
}

bool is_loopback_host(std::string_view host) {
    const auto name = host_name(host);
    return name == "localhost" || name == "127.0.0.1" || name == "[::1]";
}

// "https://192.168.1.5:8080" -> "192.168.1.5:8080"
std::string origin_authority(std::string_view origin) {
    const auto scheme = origin.find("://");
    auto rest = scheme == std::string_view::npos ? origin : origin.substr(scheme + 3);
    rest = rest.substr(0, rest.find('/'));
    return lower(rest);
}

bool valid_token(const AccessPolicy& policy, const RequestFacts& r) {
    if (policy.token.empty()) {
        return false;
    }
    if (r.authorization.starts_with(kBearer) && token_equals(r.authorization.substr(kBearer.size()), policy.token)) {
        return true;
    }
    return (!r.cookie_token.empty() && token_equals(r.cookie_token, policy.token)) ||
           (!r.query_token.empty() && token_equals(r.query_token, policy.token));
}

}  // namespace

Result<std::string> load_or_create_token(const Paths& paths, bool renew) {
    const auto file = paths.server_dir() / "token";
    if (!renew) {
        if (auto text = read_text_file(file)) {
            std::string token = *text;
            std::erase_if(token, [](char c) { return c == '\n' || c == '\r' || c == ' '; });
            if (token.size() == 2 * kTokenBytes &&
                std::ranges::all_of(token, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; })) {
                return token;
            }
        }
    }
    std::array<unsigned char, kTokenBytes> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        return make_error(ErrorCode::Internal, "Token server tidak bisa dibuat (sumber acak sistem tidak tersedia).");
    }
    std::string token;
    for (const auto b : bytes) {
        token += std::format("{:02x}", b);
    }
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (auto saved = write_text_file_atomic(file, token + "\n"); !saved) {
        return tl::unexpected(saved.error());
    }
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    return token;
}

bool token_equals(std::string_view a, std::string_view b) {
    // Length is not secret (always 64), but compare every byte regardless.
    unsigned char diff = a.size() == b.size() ? 0 : 1;
    const auto n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0 && !a.empty();
}

bool is_public_path(std::string_view path) {
    const auto under = [&](std::string_view prefix) {
        return path == prefix || path.starts_with(std::string(prefix) + "/");
    };
    return !under("/api") && !under("/ws") && !under("/media");
}

AccessDecision decide_access(const AccessPolicy& policy, const RequestFacts& r) {
    if (!policy.lan && !is_loopback_host(r.host)) {
        return AccessDecision::RejectHost;
    }
    if (!r.origin.empty() && r.origin != "null") {
        const auto origin = origin_authority(r.origin);
        // The frontend dev server (Vite on another localhost port) is fine in local mode.
        const bool both_local = !policy.lan && is_loopback_host(origin) && is_loopback_host(r.host);
        if (origin != lower(r.host) && !both_local) {
            return AccessDecision::RejectOrigin;
        }
    }
    if (r.origin == "null" && r.method != "GET" && r.method != "HEAD") {
        return AccessDecision::RejectOrigin;  // sandboxed pages and file:// cannot change data
    }
    if (!policy.lan) {
        return AccessDecision::Allow;
    }
    const bool token_ok = valid_token(policy, r);
    if (!r.query_token.empty() && token_ok) {
        return AccessDecision::AllowAndSetCookie;
    }
    if (is_public_path(r.path) || token_ok) {
        return AccessDecision::Allow;
    }
    return AccessDecision::RejectToken;
}

std::string token_cookie(std::string_view token) {
    return std::format("tc_token={}; Path=/; HttpOnly; Secure; SameSite=Strict; Max-Age={}", token,
                       kCookieMaxAgeDays * kSecondsPerDay);
}

Result<fs::path> resolve_media_path(const Paths& paths, std::string_view url_path) {
    const auto refuse = [&] { return make_error(ErrorCode::NotFound, "File tidak ditemukan.", std::string(url_path)); };
    constexpr std::string_view kPrefix = "/media/";
    if (!url_path.starts_with(kPrefix)) {
        return refuse();
    }
    auto rest = url_path.substr(kPrefix.size());
    const auto slash = rest.find('/');
    if (slash == std::string_view::npos) {
        return refuse();
    }
    const std::string project(rest.substr(0, slash));
    const auto relative = rest.substr(slash + 1);
    // "/media/_musik/<file>": songs and license proofs of the Bank Musik (no sub-folders).
    const bool music = project == kMusicMediaFolder;
    if (music && relative.find('/') != std::string_view::npos) {
        return refuse();
    }
    if (project == kBrandMediaFolder) {
        const fs::path name{std::string(relative)};
        const auto stem = name.stem().string();
        const bool known = relative == "logo.png" || relative == "end_screen.png" || stem == "intro" || stem == "outro";
        const auto file = paths.brand_dir() / name;
        std::error_code ec;
        if (!known || relative.find('/') != std::string_view::npos || !fs::is_regular_file(file, ec) ||
            !path_is_within(file, paths.brand_dir())) {
            return refuse();
        }
        return fs::canonical(file, ec);
    }
    if ((!music && !validate_project_id(project)) || relative.empty() ||
        relative.find('\\') != std::string_view::npos || relative.find('\0') != std::string_view::npos ||
        relative.find(':') != std::string_view::npos) {
        return refuse();
    }
    fs::path rel;
    std::size_t start = 0;
    while (start <= relative.size()) {
        const auto end = relative.find('/', start);
        const auto part = relative.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part.empty() || part == "." || part == ".." || part.starts_with('.')) {
            return refuse();
        }
        rel /= std::string(part);
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    const auto base = music ? paths.music_library_dir() : paths.project_dir(project);
    const auto file = base / rel;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || !path_is_within(file, base)) {
        return refuse();
    }
    return fs::canonical(file, ec);
}

Result<std::optional<ByteRange>> parse_byte_range(std::string_view header, std::uint64_t size) {
    constexpr std::string_view kUnit = "bytes=";
    if (header.empty() || !header.starts_with(kUnit)) {
        return std::optional<ByteRange>{};
    }
    auto spec = header.substr(kUnit.size());
    if (spec.find(',') != std::string_view::npos) {
        return std::optional<ByteRange>{};  // multiple ranges: send the whole file (allowed by RFC 9110)
    }
    const auto dash = spec.find('-');
    if (dash == std::string_view::npos) {
        return std::optional<ByteRange>{};
    }
    const auto number = [](std::string_view s) -> std::optional<std::uint64_t> {
        std::uint64_t v = 0;
        const auto* end = s.data() + s.size();  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        if (s.empty() || std::from_chars(s.data(), end, v).ptr != end) {
            return std::nullopt;
        }
        return v;
    };
    const auto unsatisfiable = [&] {
        return make_error(ErrorCode::InvalidArgument, "Rentang byte tidak bisa dipenuhi.", std::string(header));
    };
    const auto first = spec.substr(0, dash);
    const auto last = spec.substr(dash + 1);
    if (first.empty()) {  // suffix: the last N bytes
        const auto n = number(last);
        if (!n) {
            return std::optional<ByteRange>{};
        }
        if (*n == 0 || size == 0) {
            return unsatisfiable();
        }
        const auto len = std::min(*n, size);
        return std::optional<ByteRange>(ByteRange{size - len, len});
    }
    const auto start = number(first);
    if (!start) {
        return std::optional<ByteRange>{};
    }
    if (*start >= size) {
        return unsatisfiable();
    }
    std::uint64_t end = size - 1;
    if (!last.empty()) {
        const auto e = number(last);
        if (!e || *e < *start) {
            return std::optional<ByteRange>{};
        }
        end = std::min(*e, size - 1);
    }
    return std::optional<ByteRange>(ByteRange{*start, end - *start + 1});
}

std::string mime_type(const fs::path& file) {
    static const std::map<std::string, std::string> kTypes = {{".mp4", "video/mp4"},
                                                              {".m4v", "video/mp4"},
                                                              {".mov", "video/quicktime"},
                                                              {".webm", "video/webm"},
                                                              {".mkv", "video/x-matroska"},
                                                              {".jpg", "image/jpeg"},
                                                              {".jpeg", "image/jpeg"},
                                                              {".png", "image/png"},
                                                              {".webp", "image/webp"},
                                                              {".svg", "image/svg+xml"},
                                                              {".ico", "image/x-icon"},
                                                              {".wav", "audio/wav"},
                                                              {".mp3", "audio/mpeg"},
                                                              {".m4a", "audio/mp4"},
                                                              {".ogg", "audio/ogg"},
                                                              {".oga", "audio/ogg"},
                                                              {".opus", "audio/ogg"},
                                                              {".flac", "audio/flac"},
                                                              {".aac", "audio/aac"},
                                                              {".pdf", "application/pdf"},
                                                              {".srt", "application/x-subrip"},
                                                              {".vtt", "text/vtt"},
                                                              {".txt", "text/plain; charset=utf-8"},
                                                              {".md", "text/markdown; charset=utf-8"},
                                                              {".json", "application/json"},
                                                              {".html", "text/html; charset=utf-8"},
                                                              {".css", "text/css"},
                                                              {".js", "text/javascript"},
                                                              {".mjs", "text/javascript"},
                                                              {".webmanifest", "application/manifest+json"},
                                                              {".woff2", "font/woff2"},
                                                              {".crt", "application/x-x509-ca-cert"},
                                                              {".zip", "application/zip"}};
    const auto it = kTypes.find(lower(file.extension().string()));
    return it != kTypes.end() ? it->second : "application/octet-stream";
}

Result<FileLock> acquire_server_lock(const Paths& paths, std::chrono::milliseconds timeout,
                                     const std::function<void()>& on_wait) {
    std::error_code ec;
    fs::create_directories(paths.server_dir(), ec);
    const auto file = paths.server_dir() / "server.lock";
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool told = false;
    for (;;) {
        auto lock = FileLock::try_lock(file);
        if (lock || lock.error().code != ErrorCode::Conflict) {
            return lock;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return make_error(ErrorCode::Conflict,
                              "travelcut-server lain sudah berjalan dengan folder data " + paths.root().string() +
                                  ". Buka server itu di browser, atau hentikan dulu (Ctrl+C) sebelum menjalankan yang "
                                  "baru.");
        }
        if (!told && on_wait) {
            on_wait();
        }
        told = true;
        constexpr auto kPoll = std::chrono::milliseconds(200);
        std::this_thread::sleep_for(kPoll);
    }
}

}  // namespace tc
