#include "services/LocalCa.hpp"

#include <array>
#include <chrono>
#include <ctime>
#include <format>
#include <memory>

#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include "core/JsonFile.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

struct Deleter {
    void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); }
    void operator()(X509* p) const { X509_free(p); }
    void operator()(BIO* p) const { BIO_free(p); }
    void operator()(X509_EXTENSION* p) const { X509_EXTENSION_free(p); }
    void operator()(GENERAL_NAMES* p) const { GENERAL_NAMES_free(p); }
    void operator()(BASIC_CONSTRAINTS* p) const { BASIC_CONSTRAINTS_free(p); }
    void operator()(ASN1_TIME* p) const { ASN1_TIME_free(p); }
};
using Key = std::unique_ptr<EVP_PKEY, Deleter>;
using Cert = std::unique_ptr<X509, Deleter>;
using Bio = std::unique_ptr<BIO, Deleter>;

constexpr int kSerialBytes = 16;
constexpr int kSecondsPerDay = 86400;
constexpr long kBackdateSeconds = 3600;  // tolerate a phone clock that is a bit behind

auto openssl_error(std::string message) {
    return make_error(ErrorCode::Internal, std::move(message), "OpenSSL");
}

Result<std::string> read_file(const fs::path& file) {
    return read_text_file(file);
}

Result<Key> load_key(const fs::path& file) {
    auto text = read_file(file);
    if (!text) {
        return tl::unexpected(text.error());
    }
    const Bio bio(BIO_new_mem_buf(text->data(), static_cast<int>(text->size())));
    Key key(PEM_read_bio_PrivateKey(bio.get(), nullptr, nullptr, nullptr));
    if (!key) {
        return openssl_error("Kunci " + file.filename().string() + " rusak.");
    }
    return key;
}

Result<Cert> load_cert(const fs::path& file) {
    auto text = read_file(file);
    if (!text) {
        return tl::unexpected(text.error());
    }
    const Bio bio(BIO_new_mem_buf(text->data(), static_cast<int>(text->size())));
    Cert cert(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr));
    if (!cert) {
        return openssl_error("Sertifikat " + file.filename().string() + " rusak.");
    }
    return cert;
}

std::string bio_text(BIO* bio) {
    char* data = nullptr;
    const long size = BIO_get_mem_data(bio, &data);  // NOLINT(cppcoreguidelines-pro-type-cstyle-cast)
    return {data, static_cast<std::size_t>(size)};
}

Result<void> write_private(const fs::path& file, const std::string& text) {
    if (auto saved = write_text_file_atomic(file, text); !saved) {
        return saved;
    }
    std::error_code ec;
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    return {};
}

Result<void> save_key(const fs::path& file, EVP_PKEY* key) {
    const Bio bio(BIO_new(BIO_s_mem()));
    if (PEM_write_bio_PrivateKey(bio.get(), key, nullptr, nullptr, 0, nullptr, nullptr) != 1) {
        return openssl_error("Kunci tidak bisa disimpan.");
    }
    return write_private(file, bio_text(bio.get()));
}

Result<void> save_cert(const fs::path& file, X509* cert) {
    const Bio bio(BIO_new(BIO_s_mem()));
    if (PEM_write_bio_X509(bio.get(), cert) != 1) {
        return openssl_error("Sertifikat tidak bisa disimpan.");
    }
    return write_text_file_atomic(file, bio_text(bio.get()));
}

Result<Key> new_key() {
    Key key(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"));  // NOLINT(cppcoreguidelines-pro-type-vararg)
    if (!key) {
        return openssl_error("Kunci baru tidak bisa dibuat.");
    }
    return key;
}

bool add_ext(X509* cert, X509* issuer, int nid, const char* value) {
    X509V3_CTX ctx;
    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, issuer, cert, nullptr, nullptr, 0);
    const std::unique_ptr<X509_EXTENSION, Deleter> ext(X509V3_EXT_conf_nid(nullptr, &ctx, nid, value));
    return ext && X509_add_ext(cert, ext.get(), -1) == 1;
}

bool is_ip(const std::string& name) {
    ASN1_OCTET_STRING* ip = a2i_IPADDRESS(name.c_str());
    const bool ok = ip != nullptr;
    ASN1_OCTET_STRING_free(ip);
    return ok;
}

Result<Cert> make_cert(EVP_PKEY* key, const std::string& common_name, X509* issuer, EVP_PKEY* issuer_key, int days,
                       bool ca, const std::vector<std::string>& names) {
    Cert cert(X509_new());
    X509_set_version(cert.get(), 2);  // v3
    std::array<unsigned char, kSerialBytes> serial{};
    RAND_bytes(serial.data(), kSerialBytes);
    serial[0] &= 0x7FU;  // NOLINT(readability-magic-numbers): positive
    BIGNUM* bn = BN_bin2bn(serial.data(), kSerialBytes, nullptr);
    BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(cert.get()));
    BN_free(bn);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), -kBackdateSeconds);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), static_cast<long>(days) * kSecondsPerDay);
    X509_set_pubkey(cert.get(), key);
    X509_NAME* subject = X509_get_subject_name(cert.get());
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OpenSSL takes text as unsigned char
    X509_NAME_add_entry_by_txt(subject, "O", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>("TravelCut"), -1, -1,
                               0);
    X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_UTF8,
                               reinterpret_cast<const unsigned char*>(common_name.c_str()), -1, -1,  // NOLINT
                               0);
    X509* signer = issuer != nullptr ? issuer : cert.get();
    X509_set_issuer_name(cert.get(), X509_get_subject_name(signer));

    bool ok = true;
    if (ca) {
        ok = add_ext(cert.get(), signer, NID_basic_constraints, "critical,CA:TRUE,pathlen:0") &&
             add_ext(cert.get(), signer, NID_key_usage, "critical,keyCertSign,cRLSign") &&
             add_ext(cert.get(), signer, NID_subject_key_identifier, "hash");
    } else {
        std::string san;
        for (const auto& n : names) {
            san += (san.empty() ? "" : ",") + std::string(is_ip(n) ? "IP:" : "DNS:") + n;
        }
        ok = add_ext(cert.get(), signer, NID_basic_constraints, "critical,CA:FALSE") &&
             add_ext(cert.get(), signer, NID_key_usage, "critical,digitalSignature") &&
             add_ext(cert.get(), signer, NID_ext_key_usage, "serverAuth") &&
             add_ext(cert.get(), signer, NID_subject_key_identifier, "hash") &&
             add_ext(cert.get(), signer, NID_authority_key_identifier, "keyid:always") &&
             (san.empty() || add_ext(cert.get(), signer, NID_subject_alt_name, san.c_str()));
    }
    if (!ok || X509_sign(cert.get(), issuer_key != nullptr ? issuer_key : key, EVP_sha256()) == 0) {
        return openssl_error("Sertifikat tidak bisa dibuat.");
    }
    return cert;
}

std::string asn1_time_iso(const ASN1_TIME* t) {
    std::tm tm{};
    if (ASN1_TIME_to_tm(t, &tm) != 1) {
        return {};
    }
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", tm.tm_year + 1900, tm.tm_mon + 1,  // NOLINT
                       tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

// 4 bytes -> "192.168.1.5"; 16 bytes -> "0:0:0:0:0:0:0:1" (uncompressed, compared via ip_bytes()).
std::string ip_text(const ASN1_OCTET_STRING* ip) {
    const unsigned char* d = ASN1_STRING_get0_data(ip);
    const int n = ASN1_STRING_length(ip);
    std::string out;
    constexpr int kV4 = 4;
    constexpr int kV6 = 16;
    if (n == kV4) {
        for (int i = 0; i < kV4; ++i) {
            out += std::format("{}{}", i == 0 ? "" : ".",
                               d[i]);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        }
    } else if (n == kV6) {
        for (int i = 0; i < kV6; i += 2) {
            const unsigned group = (static_cast<unsigned>(d[i]) << 8U) | d[i + 1];  // NOLINT
            out += std::format("{}{:x}", i == 0 ? "" : ":", group);
        }
    }
    return out;
}

// Binary form of an IP address text, for comparing "::1" with "0:0:0:0:0:0:0:1".
std::string ip_bytes(const std::string& text) {
    ASN1_OCTET_STRING* ip = a2i_IPADDRESS(text.c_str());
    if (ip == nullptr) {
        return text;
    }
    std::string out(reinterpret_cast<const char*>(ASN1_STRING_get0_data(ip)),  // NOLINT
                    static_cast<std::size_t>(ASN1_STRING_length(ip)));
    ASN1_OCTET_STRING_free(ip);
    return out;
}

std::vector<std::string> alt_names(X509* cert) {
    std::vector<std::string> names;
    const std::unique_ptr<GENERAL_NAMES, Deleter> sans(
        static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(cert, NID_subject_alt_name, nullptr, nullptr)));
    if (!sans) {
        return names;
    }
    for (int i = 0; i < sk_GENERAL_NAME_num(sans.get()); ++i) {
        const GENERAL_NAME* gn = sk_GENERAL_NAME_value(sans.get(), i);
        if (gn->type == GEN_DNS) {
            const auto* s = gn->d.dNSName;  // NOLINT(cppcoreguidelines-pro-type-union-access): OpenSSL API
            names.emplace_back(reinterpret_cast<const char*>(ASN1_STRING_get0_data(s)),  // NOLINT
                               static_cast<std::size_t>(ASN1_STRING_length(s)));
        } else if (gn->type == GEN_IPADD) {
            names.push_back(ip_text(gn->d.iPAddress));  // NOLINT(cppcoreguidelines-pro-type-union-access)
        }
    }
    return names;
}

bool expires_soon(X509* cert) {
    const std::unique_ptr<ASN1_TIME, Deleter> limit(
        X509_time_adj_ex(nullptr, kRenewBeforeDays, 0, nullptr));  // now + 30 days
    return X509_cmp_time(X509_get0_notAfter(cert), nullptr) <= 0 ||
           ASN1_TIME_compare(X509_get0_notAfter(cert), limit.get()) < 0;
}

std::string host_label(const std::vector<std::string>& names) {
    for (const auto& n : names) {
        if (n != "localhost" && !is_ip(n)) {
            return n;
        }
    }
    return "komputer ini";
}

}  // namespace

Result<TlsFiles> ensure_tls_files(const fs::path& dir, const std::vector<std::string>& names) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
    TlsFiles files{dir / "travelcut-ca.crt", dir / "ca.key", dir / "server.crt", dir / "server.key"};

    // ---- CA: made once, kept for 10 years (the phone trusts it)
    Key ca_key;
    Cert ca_cert;
    auto loaded_key = load_key(files.ca_key);
    auto loaded_cert = load_cert(files.ca_cert);
    if (loaded_key && loaded_cert && X509_cmp_time(X509_get0_notAfter(loaded_cert->get()), nullptr) > 0) {
        ca_key = std::move(*loaded_key);
        ca_cert = std::move(*loaded_cert);
    } else {
        auto key = new_key();
        if (!key) {
            return tl::unexpected(key.error());
        }
        auto cert = make_cert(key->get(), "TravelCut CA lokal (" + host_label(names) + ")", nullptr, nullptr,
                              kCaValidityDays, true, {});
        if (!cert) {
            return tl::unexpected(cert.error());
        }
        if (auto s = save_key(files.ca_key, key->get()); !s) {
            return tl::unexpected(s.error());
        }
        if (auto s = save_cert(files.ca_cert, cert->get()); !s) {
            return tl::unexpected(s.error());
        }
        ca_key = std::move(*key);
        ca_cert = std::move(*cert);
        fs::remove(files.cert, ec);  // signed by the old CA
    }

    // ---- server certificate: renewed when needed
    bool renew = true;
    if (auto cert = load_cert(files.cert); cert && load_key(files.key)) {
        std::vector<std::string> have;
        for (const auto& n : alt_names(cert->get())) {
            have.push_back(is_ip(n) ? ip_bytes(n) : n);
        }
        const bool all_names = std::ranges::all_of(names, [&](const std::string& n) {
            return std::ranges::find(have, is_ip(n) ? ip_bytes(n) : n) != have.end();
        });
        renew =
            !all_names || expires_soon(cert->get()) || X509_verify(cert->get(), X509_get0_pubkey(ca_cert.get())) != 1;
    }
    if (renew) {
        auto key = new_key();
        if (!key) {
            return tl::unexpected(key.error());
        }
        auto cert = make_cert(key->get(), "TravelCut di " + host_label(names), ca_cert.get(), ca_key.get(),
                              kServerCertValidityDays, false, names);
        if (!cert) {
            return tl::unexpected(cert.error());
        }
        if (auto s = save_key(files.key, key->get()); !s) {
            return tl::unexpected(s.error());
        }
        if (auto s = save_cert(files.cert, cert->get()); !s) {
            return tl::unexpected(s.error());
        }
    }
    return files;
}

Result<CertificateInfo> read_certificate(const fs::path& file) {
    auto cert = load_cert(file);
    if (!cert) {
        return tl::unexpected(cert.error());
    }
    CertificateInfo info;
    info.names = alt_names(cert->get());
    info.not_after = asn1_time_iso(X509_get0_notAfter(cert->get()));
    const Bio bio(BIO_new(BIO_s_mem()));
    X509_NAME_print_ex(bio.get(), X509_get_subject_name(cert->get()), 0, XN_FLAG_RFC2253);
    info.subject = bio_text(bio.get());
    std::array<unsigned char, EVP_MAX_MD_SIZE> md{};
    unsigned int len = 0;
    X509_digest(cert->get(), EVP_sha256(), md.data(), &len);
    for (unsigned int i = 0; i < len; ++i) {
        info.sha256_fingerprint += std::format("{}{:02X}", i == 0 ? "" : ":", md.at(i));
    }
    info.is_ca = X509_check_ca(cert->get()) != 0;
    return info;
}

Result<bool> certificate_signed_by(const fs::path& cert, const fs::path& ca_cert) {
    auto c = load_cert(cert);
    auto ca = load_cert(ca_cert);
    if (!c) {
        return tl::unexpected(c.error());
    }
    if (!ca) {
        return tl::unexpected(ca.error());
    }
    return X509_verify(c->get(), X509_get0_pubkey(ca->get())) == 1 &&
           X509_check_issued(ca->get(), c->get()) == X509_V_OK;
}

}  // namespace tc
