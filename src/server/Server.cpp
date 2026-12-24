#include "server/Server.hpp"

#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <sstream>

#include <drogon/WebSocketController.h>
#include <drogon/drogon.h>
#include <spdlog/spdlog.h>

#include "app/Api.hpp"
#include "app/JobExecutor.hpp"
#include "app/JobManager.hpp"
#include "app/MusicBank.hpp"
#include "app/MusicJobs.hpp"
#include "app/Pipeline.hpp"
#include "app/SampleProject.hpp"
#include "app/ServerSecurity.hpp"
#include "core/Doctor.hpp"
#include "core/Embedded.hpp"
#include "core/ProjectStore.hpp"
#include "core/QrCode.hpp"
#include "core/Version.hpp"
#include "services/HttpClient.hpp"
#include "services/LocalCa.hpp"
#include "services/Network.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"

#if defined(TRAVELCUT_EMBED_WEB)
namespace tc::embedded {
std::span<const EmbeddedFile> web_files();
}  // namespace tc::embedded
#endif

namespace fs = std::filesystem;
using drogon::HttpRequestPtr;
using DrogonResponse = drogon::HttpResponse;
using drogon::HttpResponsePtr;

namespace tc::server {

// ---------------------------------------------------------------- WebSocket /ws

constexpr auto kPingInterval = std::chrono::seconds(30);

// Sends JobManager events to every connected browser.

class EventSocket final : public drogon::WebSocketController<EventSocket, false> {
public:
    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/ws");
    WS_PATH_LIST_END

    // NOLINTNEXTLINE(cppcoreguidelines-rvalue-reference-param-not-moved): Drogon interface, messages are ignored
    void handleNewMessage(const drogon::WebSocketConnectionPtr& /*conn*/, std::string&& /*message*/,
                          const drogon::WebSocketMessageType& /*type*/) override {}

    void handleNewConnection(const HttpRequestPtr& /*req*/, const drogon::WebSocketConnectionPtr& conn) override {
        conn->setPingMessage("", kPingInterval);
        conn->send(nlohmann::json{{"type", "hello"}, {"version", kVersion}}.dump());
        const std::scoped_lock lock(mutex_);
        connections_.insert(conn);
    }

    void handleConnectionClosed(const drogon::WebSocketConnectionPtr& conn) override {
        const std::scoped_lock lock(mutex_);
        connections_.erase(conn);
    }

    void broadcast(const std::string& message) {
        std::set<drogon::WebSocketConnectionPtr> targets;
        {
            const std::scoped_lock lock(mutex_);
            targets = connections_;
        }
        for (const auto& conn : targets) {
            if (conn->connected()) {
                conn->send(message);
            }
        }
    }

private:
    std::mutex mutex_;
    std::set<drogon::WebSocketConnectionPtr> connections_;
};

namespace {

constexpr int kExitProblem = 1;
constexpr std::size_t kMaxBodyBytes = 64UL * 1024UL * 1024UL;  // plans, pasted answers, settings

// ---------------------------------------------------------------- helpers

HttpResponsePtr to_http(const ApiResponse& r) {
    auto response = DrogonResponse::newHttpResponse();
    response->setStatusCode(static_cast<drogon::HttpStatusCode>(r.status));
    response->setContentTypeString(r.content_type);
    response->setBody(r.body);
    for (const auto& [key, value] : r.headers) {
        response->addHeader(key, value);
    }
    response->addHeader("Cache-Control", "no-store");
    return response;
}

HttpResponsePtr error_response(int status, const std::string& code, const std::string& message) {
    return to_http(ApiResponse::json(status, {{"error", {{"code", code}, {"message", message}}}}));
}

std::string cookie_value(const HttpRequestPtr& req, const std::string& name) {
    return req->getCookie(name);
}

// Serves the frontend: embedded files, a build folder, or a placeholder page before Fase 7B.
class StaticSite {
public:
    explicit StaticSite(std::optional<fs::path> dir) : dir_(std::move(dir)) {}

    HttpResponsePtr serve(const std::string& path) const {
        std::string rel = path == "/" ? std::string("index.html") : path.substr(1);
        if (rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos) {
            return error_response(drogon::k404NotFound, "not_found", "File tidak ditemukan.");
        }
        auto found = find(rel);
        if (!found && fs::path(rel).extension().empty()) {
            rel = "index.html";  // single-page app: the frontend handles the route
            found = find(rel);
        }
        if (!found) {
            if (rel == "index.html") {
                return placeholder();
            }
            return error_response(drogon::k404NotFound, "not_found", "File tidak ditemukan.");
        }
        auto response = DrogonResponse::newHttpResponse();
        response->setContentTypeString(mime_type(rel));
        response->setBody(std::move(*found));
        response->addHeader("Cache-Control",
                            rel.starts_with("assets/") ? "public, max-age=31536000, immutable" : "no-cache");
        return response;
    }

private:
    [[nodiscard]] std::optional<std::string> find(const std::string& rel) const {
        if (dir_) {
            const auto file = *dir_ / rel;
            std::error_code ec;
            if (!fs::is_regular_file(file, ec) || !path_is_within(file, *dir_)) {
                return std::nullopt;
            }
            const std::ifstream in(file, std::ios::binary);
            std::ostringstream text;
            text << in.rdbuf();
            return text.str();
        }
#if defined(TRAVELCUT_EMBED_WEB)
        if (auto data = find_embedded(embedded::web_files(), rel)) {
            return std::string(*data);
        }
#endif
        return std::nullopt;
    }

    static HttpResponsePtr placeholder() {
        auto response = DrogonResponse::newHttpResponse();
        response->setContentTypeString("text/html; charset=utf-8");
        response->setBody(std::format(R"(<!DOCTYPE html>
<html lang="id"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>TravelCut</title>
<style>body{{font-family:system-ui,sans-serif;max-width:40rem;margin:3rem auto;padding:0 1rem;line-height:1.5}}
code{{background:#eee;padding:.1rem .3rem;border-radius:.2rem}}</style></head>
<body><h1>TravelCut {} berjalan</h1>
<p>Server sudah siap. Tampilan web (GUI) belum terpasang di versi ini; GUI dibuat di Fase 7B.</p>
<p>Sementara itu, pakai perintah <code>travelcut</code> di terminal, atau API di <code>/api</code>
(contoh: <a href="/api/health">/api/health</a>, <a href="/api/projects">/api/projects</a>).
Daftar lengkap ada di <code>docs/openapi.yaml</code>, panduan di <code>docs/panduan/07a-server.md</code>.</p>
</body></html>)",
                                      kVersion));
        return response;
    }

    std::optional<fs::path> dir_;
};

DoctorReport doctor_report(const Config& config, const Paths& paths) {
    ReprocProcessRunner process;
    CprHttpClient http;
    const SystemProbe system;
    return run_doctor(config, paths, DoctorDeps{process, http, system});
}

fs::path home_dir() {
    const auto env = system_env();
    if (auto home = env("HOME")) {
        return *home;
    }
    if (auto profile = env("USERPROFILE")) {
        return *profile;
    }
    return {};
}

}  // namespace

int run_server(const Paths& paths, const Config& config, const ServerOptions& options) {
    const bool lan = options.lan.value_or(config.server.lan);
    const int port = options.port.value_or(config.server.port);
    const std::string bind_host = lan ? "0.0.0.0" : "127.0.0.1";
    constexpr auto kWaitForPrevious = std::chrono::minutes(3);
    auto server_lock = acquire_server_lock(paths, kWaitForPrevious, [] {
        std::cout << "Menunggu travelcut-server sebelumnya selesai berhenti (bisa sampai 1–2 menit saat transkripsi "
                     "sedang berjalan)…\n"
                  << std::flush;
    });
    if (!server_lock) {
        std::cerr << "Kesalahan: " << server_lock.error().message << "\n";
        return kExitProblem;
    }
    if (!port_free(bind_host, port)) {
        std::cerr << std::format(
            "Kesalahan: port {} sudah dipakai program lain (mungkin travelcut-server lain masih jalan). Tutup program "
            "itu, atau pilih port lain: travelcut-server --port {}\n",
            port, port + 1);
        return kExitProblem;
    }

    // ---- security: token and certificates (LAN mode)
    AccessPolicy policy;
    policy.lan = lan;
    ServerInfo info;
    info.lan = lan;
    info.https = lan;
    info.port = port;
    std::optional<TlsFiles> tls;
    if (lan) {
        auto token = load_or_create_token(paths, options.renew_token);
        if (!token) {
            std::cerr << "Kesalahan: " << token.error().message << "\n";
            return kExitProblem;
        }
        policy.token = *token;
        info.token = *token;
        std::vector<std::string> names = {"localhost", "127.0.0.1", "::1"};
        const auto host = host_name();
        if (!host.empty()) {
            names.push_back(host);
            names.push_back(host + ".local");
        }
        const auto ips = lan_addresses();
        names.insert(names.end(), ips.begin(), ips.end());
        auto files = ensure_tls_files(paths.server_dir() / "tls", names);
        if (!files) {
            std::cerr << "Kesalahan: sertifikat HTTPS tidak bisa dibuat. " << files.error().message << "\n";
            return kExitProblem;
        }
        tls = *files;
        if (auto ca = read_certificate(files->ca_cert)) {
            info.ca_fingerprint = ca->sha256_fingerprint;
        }
        for (const auto& ip : ips) {
            info.urls.push_back(std::format("https://{}:{}", ip, port));
        }
        info.urls.push_back(std::format("https://localhost:{}", port));
    } else {
        info.urls.push_back(std::format("http://localhost:{}", port));
    }

    // ---- jobs
    const auto load_cfg = [&paths]() { return load_config(paths.config_file()); };
    JobManager jobs(paths, make_job_executor(paths, load_cfg));
    auto socket = std::make_shared<EventSocket>();
    jobs.set_listener([socket](const JobEvent& event) { socket->broadcast(event.to_json().dump()); });
    jobs.start();
    // Bank Musik: imports songs that land in music/inbox/ every half minute.
    constexpr auto kInboxWatch = std::chrono::seconds(30);
    MusicJobs music(make_music_executor(paths, load_cfg), [&paths] { return inbox_ready(paths); }, kInboxWatch);
    music.start();

    ReprocProcessRunner sample_runner;
    std::error_code cwd_ec;
    const auto samples_dir = find_samples_dir(fs::current_path(cwd_ec));
    Api api(ApiDeps{
        .paths = paths,
        .jobs = jobs,
        .load_config = load_cfg,
        .doctor = [&paths](const Config& c) { return doctor_report(c, paths); },
        .stage_states = [&paths](const Config& c, const std::string& project,
                                 const RenderOptions& render) { return stage_states(paths, c, project, render); },
        .server_info = [info] { return info; },
        .home = home_dir(),
        .create_sample = [&paths, &sample_runner, &load_cfg, samples_dir](bool use_samples) -> Result<models::Project> {
            auto current = load_cfg();
            if (!current) {
                return tl::unexpected(current.error());
            }
            return create_sample_project(paths, sample_runner, current->tools,
                                         use_samples ? samples_dir : std::nullopt);
        },
        .samples_dir = samples_dir,
        .music = &music,
        .process = &sample_runner});
    const StaticSite site(options.web_dir);

    auto& app = drogon::app();
    app.setLogLevel(options.verbose ? trantor::Logger::kDebug : trantor::Logger::kWarn);
    app.setThreadNum(4);  // NOLINT(readability-magic-numbers)
    app.setClientMaxBodySize(kMaxBodyBytes);
    app.setClientMaxMemoryBodySize(kMaxBodyBytes);
    app.setServerHeaderField("TravelCut");
    // Drogon's temporary upload folder; by default it would be created in the current folder.
    app.setUploadPath((paths.server_dir() / "uploads").string());
    app.addListener(bind_host, static_cast<std::uint16_t>(port), tls.has_value(), tls ? tls->cert.string() : "",
                    tls ? tls->key.string() : "");

    // Drogon fixes the handler signatures (callbacks taken by rvalue reference, called in place).
    // NOLINTBEGIN(cppcoreguidelines-rvalue-reference-param-not-moved)
    // ---- access control for every request, WebSocket upgrades included
    app.registerPreRoutingAdvice(
        [policy](const HttpRequestPtr& req, drogon::AdviceCallback&& reject, drogon::AdviceChainCallback&& pass) {
            RequestFacts facts;
            facts.method = req->methodString();
            facts.path = req->path();
            facts.host = req->getHeader("host");
            facts.origin = req->getHeader("origin");
            facts.authorization = req->getHeader("authorization");
            facts.cookie_token = cookie_value(req, "tc_token");
            facts.query_token = req->getParameter("token");
            switch (decide_access(policy, facts)) {
            case AccessDecision::Allow:
                pass();
                return;
            case AccessDecision::AllowAndSetCookie:
                if (req->method() == drogon::Get && is_public_path(facts.path)) {
                    // Opened from the QR/link with ?token=: remember it, then drop it from the address bar.
                    auto redirect = DrogonResponse::newRedirectionResponse(facts.path, drogon::k303SeeOther);
                    redirect->addHeader("Set-Cookie", token_cookie(policy.token));
                    reject(redirect);
                    return;
                }
                pass();
                return;
            case AccessDecision::RejectHost:
                reject(error_response(421, "host_rejected",  // NOLINT(readability-magic-numbers)
                                      "Alamat ini tidak diizinkan. Buka lewat http://localhost, atau aktifkan mode "
                                      "LAN untuk membuka dari perangkat lain."));
                return;
            case AccessDecision::RejectOrigin:
                reject(error_response(drogon::k403Forbidden, "origin_rejected",
                                      "Permintaan dari situs lain ditolak demi keamanan."));
                return;
            case AccessDecision::RejectToken:
                reject(error_response(drogon::k401Unauthorized, "unauthorized",
                                      "Butuh token. Buka tautan bertoken yang tampil saat server dijalankan, atau "
                                      "pindai QR di halaman Pengaturan."));
                return;
            }
        });
    app.registerPostHandlingAdvice([](const HttpRequestPtr& /*req*/, const HttpResponsePtr& resp) {
        resp->addHeader("X-Content-Type-Options", "nosniff");
        resp->addHeader("Referrer-Policy", "no-referrer");  // the token may be in the address
        resp->addHeader("X-Frame-Options", "DENY");
    });

    // ---- API
    app.registerHandlerViaRegex(
        "^/api(/.*)?$",
        [&api](const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& callback) {
            ApiRequest request;
            request.method = req->methodString();
            request.path = req->path();
            for (const auto& [key, value] : req->getParameters()) {
                request.query[key] = value;
            }
            request.body = std::string(req->body());
            callback(to_http(api.handle(request)));
        },
        {drogon::Get, drogon::Post, drogon::Put, drogon::Patch, drogon::Delete});

    // ---- media with HTTP Range
    app.registerHandlerViaRegex(
        "^/media/.*$",
        [&paths](const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& callback) {
            auto file = resolve_media_path(paths, req->path());
            if (!file) {
                callback(error_response(drogon::k404NotFound, "not_found", "File tidak ditemukan."));
                return;
            }
            std::error_code ec;
            const auto size = fs::file_size(*file, ec);
            auto range = parse_byte_range(req->getHeader("range"), size);
            if (!range) {
                auto response = error_response(drogon::k416RequestedRangeNotSatisfiable, "range",
                                               "Rentang byte tidak bisa dipenuhi.");
                response->addHeader("Content-Range", std::format("bytes */{}", size));
                callback(response);
                return;
            }
            const auto type = mime_type(*file);
            HttpResponsePtr response;
            if (*range) {
                response = DrogonResponse::newFileResponse(file->string(), (*range)->offset, (*range)->length, true, "",
                                                           drogon::CT_CUSTOM, type);
            } else {
                response = DrogonResponse::newFileResponse(file->string(), "", drogon::CT_CUSTOM, type);
            }
            response->addHeader("Accept-Ranges", "bytes");
            response->addHeader("Cache-Control", "no-cache");
            response->addHeader("X-Content-Type-Options", "nosniff");
            if (req->path().starts_with(std::format("/media/{}/", kMusicMediaFolder))) {
                // License proofs come from the user's downloads (a saved HTML page, a PDF): shown,
                // never allowed to run scripts in TravelCut's origin.
                response->addHeader("Content-Security-Policy", "sandbox");
            }
            callback(response);
        },
        {drogon::Get, drogon::Head});

    // ---- CA certificate for the phone (public: certificates are not secret)
    app.registerHandler(
        "/ca.crt",
        [tls](const HttpRequestPtr& /*req*/, std::function<void(const HttpResponsePtr&)>&& callback) {
            if (!tls) {
                callback(error_response(drogon::k404NotFound, "not_found",
                                        "Sertifikat hanya ada di mode LAN. Jalankan travelcut-server --lan."));
                return;
            }
            callback(DrogonResponse::newFileResponse(tls->ca_cert.string(), "travelcut-ca.crt", drogon::CT_CUSTOM,
                                                     "application/x-x509-ca-cert"));
        },
        {drogon::Get});

    // ---- frontend
    app.setDefaultHandler([&site](const HttpRequestPtr& req, std::function<void(const HttpResponsePtr&)>&& callback) {
        if (req->method() != drogon::Get && req->method() != drogon::Head) {
            callback(error_response(drogon::k405MethodNotAllowed, "method_not_allowed", "Metode tidak didukung."));
            return;
        }
        callback(site.serve(req->path()));
    });
    // NOLINTEND(cppcoreguidelines-rvalue-reference-param-not-moved)

    app.registerController(socket);

    // Drogon stops on SIGINT/SIGTERM; afterwards the JobManager destructor puts the running job back
    // in the queue (it resumes on the next start).
    app.registerBeginningAdvice([lan, &info] {
        std::cout << std::format("TravelCut {} siap.\n", kVersion);
        if (lan) {
            std::cout << "Mode LAN (HTTPS + token). Buka dari HP di Wi-Fi yang sama:\n";
            for (const auto& url : info.urls) {
                std::cout << "  " << url << "/?token=" << info.token << "\n";
            }
            if (!info.urls.empty()) {
                if (auto qr = qr_terminal(info.urls.front() + "/?token=" + info.token)) {
                    std::cout << "Pindai dengan kamera HP:\n" << *qr;
                }
                std::cout << "Pertama kali: pasang sertifikat dari " << info.urls.front()
                          << "/ca.crt (lihat docs/panduan/07a-server.md).\n";
            }
            std::cout << "Sidik jari CA (SHA-256): " << info.ca_fingerprint << "\n";
        } else {
            std::cout << "Buka di browser komputer ini: " << info.urls.front() << "\n";
        }
        std::cout << "Tekan Ctrl+C untuk berhenti. Pekerjaan yang sedang jalan dilanjutkan saat server dijalankan "
                     "lagi.\n"
                  << std::flush;
    });
    app.run();
    spdlog::info("Server berhenti.");
    return 0;
}

}  // namespace tc::server
