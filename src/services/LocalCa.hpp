#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/Error.hpp"

namespace tc {

// HTTPS for LAN mode. Browsers only allow Service Worker, microphone and notifications in a
// secure context, so the server gets a certificate from a local certificate authority (CA) that
// the user installs once on the phone.
struct TlsFiles {
    std::filesystem::path ca_cert;  // install this on the phone (public)
    std::filesystem::path ca_key;   // never leaves <DATA>/server/tls (owner-only)
    std::filesystem::path cert;
    std::filesystem::path key;
};

struct CertificateInfo {
    std::vector<std::string> names;  // subjectAltName entries: DNS names and IP addresses
    std::string subject;
    std::string not_after;           // ISO-8601 UTC
    std::string sha256_fingerprint;  // "AB:CD:..."
    bool is_ca{false};
};

// Validity: CA 10 years; server certificate 397 days (the limit browsers accept).
inline constexpr int kCaValidityDays = 3650;
inline constexpr int kServerCertValidityDays = 397;
inline constexpr int kRenewBeforeDays = 30;

// Creates the CA once and a server certificate for `names` ("localhost", "127.0.0.1", the LAN
// IP addresses, the computer name). The server certificate is made again when it expires within
// kRenewBeforeDays, was not signed by the current CA, or lacks a name (the LAN IP changed).
Result<TlsFiles> ensure_tls_files(const std::filesystem::path& dir, const std::vector<std::string>& names);

Result<CertificateInfo> read_certificate(const std::filesystem::path& file);

// True when `cert` was signed by `ca_cert`.
Result<bool> certificate_signed_by(const std::filesystem::path& cert, const std::filesystem::path& ca_cert);

}  // namespace tc
