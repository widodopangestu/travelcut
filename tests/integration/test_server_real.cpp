// travelcut-server end to end: the real binary on a free port, HTTP and HTTPS clients,
// WebSocket, media with Range, and job recovery after a restart.

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <cpr/cpr.h>
#include <drogon/HttpRequest.h>
#include <drogon/WebSocketClient.h>
#include <trantor/net/EventLoopThread.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <nlohmann/json.hpp>
#include <reproc++/reproc.hpp>

#if !defined(_WIN32)
#include <unistd.h>  // getpid
#endif

#include "core/Document.hpp"
#include "core/Models.hpp"
#include "services/Network.hpp"
#include "support/TestSupport.hpp"

using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

int free_port() {
    for (int port = 18500 + static_cast<int>(::getpid() % 500); port < 20000; ++port) {
        if (tc::port_free("0.0.0.0", port)) {
            return port;
        }
    }
    FAIL("no free port");
    return 0;
}

// travelcut-server as a child process, stopped (SIGTERM, then kill) on destruction.
class Server {
public:
    Server(const fs::path& data, int port, bool lan) : port_(port), lan_(lan), data_(data) {
        std::vector<std::string> argv = {TC_SERVER_BINARY, "--data-dir",         data.string(),
                                         "--port",         std::to_string(port), lan ? "--lan" : "--lokal"};
        reproc::options options;
        options.redirect.path = log_path_cstr();  // stdout and stderr
        options.stop = {{reproc::stop::terminate, reproc::milliseconds(5000)},
                        {reproc::stop::kill, reproc::milliseconds(2000)},
                        {}};
        REQUIRE_FALSE(process_.start(argv, options));
        const auto deadline = std::chrono::steady_clock::now() + 20s;
        while (std::chrono::steady_clock::now() < deadline) {
            auto r = get("/api/health");
            if (r.status_code == 200 || r.status_code == 401) {
                return;
            }
            std::this_thread::sleep_for(100ms);
        }
        FAIL("travelcut-server did not start:\n" << tc::test::read_file(log_path()));
    }
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    Server(Server&&) = delete;
    Server& operator=(Server&&) = delete;
    ~Server() { stop(); }

    void stop() {
        if (!stopped_) {
            (void)process_.stop({{reproc::stop::terminate, reproc::milliseconds(8000)},
                                 {reproc::stop::kill, reproc::milliseconds(2000)},
                                 {}});
            stopped_ = true;
        }
    }

    [[nodiscard]] std::string url(const std::string& path) const {
        return std::string(lan_ ? "https" : "http") + "://localhost:" + std::to_string(port_) + path;
    }
    [[nodiscard]] fs::path ca() const { return data_ / "server" / "tls" / "travelcut-ca.crt"; }
    [[nodiscard]] std::string token() const {
        auto t = tc::test::read_file(data_ / "server" / "token");
        t.erase(t.find_last_not_of("\r\n") + 1);
        return t;
    }
    [[nodiscard]] std::string log() const { return tc::test::read_file(log_path()); }
    [[nodiscard]] int port() const { return port_; }

    template <class... Extra>
    cpr::Response get(const std::string& path, Extra&&... extra) const {
        if (lan_) {
            return cpr::Get(cpr::Url{url(path)}, cpr::Ssl(cpr::ssl::CaInfo{ca().string()}), cpr::Timeout{10s},
                            std::forward<Extra>(extra)...);
        }
        return cpr::Get(cpr::Url{url(path)}, cpr::Timeout{10s}, std::forward<Extra>(extra)...);
    }

private:
    [[nodiscard]] fs::path log_path() const {
        return data_.parent_path() / ("server-" + std::to_string(port_) + ".log");
    }
    const char* log_path_cstr() {
        log_ = log_path().string();
        return log_.c_str();
    }

    int port_;
    bool lan_;
    fs::path data_;
    std::string log_;
    reproc::process process_;
    bool stopped_{false};
};

void make_clip(const fs::path& file) {
    tc::ReprocProcessRunner runner;
    fs::create_directories(file.parent_path());
    auto r = runner.run({"ffmpeg",    "-hide_banner",
                         "-nostdin",  "-y",
                         "-loglevel", "error",
                         "-f",        "lavfi",
                         "-i",        "testsrc=size=640x360:rate=30",
                         "-f",        "lavfi",
                         "-i",        "sine=frequency=440",
                         "-t",        "2",
                         "-c:v",      "libx264",
                         "-pix_fmt",  "yuv420p",
                         "-c:a",      "aac",
                         "-shortest", file.string()},
                        {});
    REQUIRE(r);
    REQUIRE(r->exit_code == 0);
}

json wait_job(const Server& server, const std::string& id, const cpr::Header& auth = {}) {
    for (int i = 0; i < 300; ++i) {
        auto r = server.get("/api/jobs/" + id, auth);
        REQUIRE(r.status_code == 200);
        auto job = json::parse(r.text);
        const auto status = job["status"].get<std::string>();
        if (status != "antri" && status != "berjalan") {
            return job;
        }
        std::this_thread::sleep_for(100ms);
    }
    FAIL("job " << id << " did not finish");
    return {};
}

}  // namespace

TEST_CASE("server help is Indonesian", "[server]") {
    tc::ReprocProcessRunner runner;
    auto r = runner.run({TC_SERVER_BINARY, "--help"}, {});
    REQUIRE(r);
    CHECK(r->exit_code == 0);
    CHECK_THAT(r->out, ContainsSubstring("Mode LAN"));
    CHECK_THAT(r->out, ContainsSubstring("--token-baru"));
    CHECK_THAT(r->out, ContainsSubstring("Tampilkan bantuan"));
    CHECK_THAT(r->out, ContainsSubstring("07a-server.md"));
    CHECK_THAT(r->out, ContainsSubstring("--port ANGKA"));

    auto bad_port = runner.run({TC_SERVER_BINARY, "--port", "0"}, {});
    REQUIRE(bad_port);
    CHECK(bad_port->exit_code == 2);
    CHECK_THAT(bad_port->err, ContainsSubstring("Port harus angka 1 sampai 65535"));
    auto both = runner.run({TC_SERVER_BINARY, "--lan", "--lokal"}, {});
    REQUIRE(both);
    CHECK(both->exit_code == 2);
    CHECK_THAT(both->err, ContainsSubstring("tidak boleh dipakai bersamaan"));
}

TEST_CASE("local server: security, jobs, media, WebSocket and restart", "[server]") {
    tc::test::TempDir dir;
    const auto data = dir.path() / "data";
    const auto footage = dir.path() / "footage";
    make_clip(footage / "pantai.mp4");
    const int port = free_port();
    auto server = std::make_unique<Server>(data, port, false);

    auto health = server->get("/api/health");
    CHECK(health.status_code == 200);
    CHECK(health.header["x-content-type-options"] == "nosniff");
    CHECK(server->get("/api/health", cpr::Header{{"Host", "evil.example"}}).status_code == 421);
    auto csrf = cpr::Post(cpr::Url{server->url("/api/projects")}, cpr::Header{{"Origin", "https://evil.example"}},
                          cpr::Body{"{}"});
    CHECK(csrf.status_code == 403);
    auto page = server->get("/");
    CHECK(page.status_code == 200);
    CHECK_THAT(page.text, ContainsSubstring("TravelCut"));
    CHECK(server->get("/proyek/abc").status_code == 200);  // frontend route
    CHECK(server->get("/assets/tidak-ada.js").status_code == 404);
    CHECK(server->get("/ca.crt").status_code == 404);  // only in LAN mode
    CHECK(fs::exists(data / "server" / "uploads"));
    CHECK_FALSE(fs::exists(fs::current_path() / "uploads"));

    // ---- project + job over HTTP
    auto created = cpr::Post(cpr::Url{server->url("/api/projects")}, cpr::Header{{"Content-Type", "application/json"}},
                             cpr::Body{json{{"id", "uji"}, {"inputs", {footage.string()}}}.dump()});
    REQUIRE(created.status_code == 201);

    // WebSocket: hello, then the events of the job.
    trantor::EventLoopThread loop_thread;
    loop_thread.run();
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<json> messages;
    auto ws = drogon::WebSocketClient::newWebSocketClient("127.0.0.1", static_cast<uint16_t>(port), false,
                                                          loop_thread.getLoop());
    ws->setMessageHandler(
        [&](std::string&& message, const drogon::WebSocketClientPtr&, const drogon::WebSocketMessageType& type) {
            if (type == drogon::WebSocketMessageType::Text) {
                const std::scoped_lock lock(mutex);
                messages.push_back(json::parse(message));
                cv.notify_all();
            }
        });
    auto ws_request = drogon::HttpRequest::newHttpRequest();
    ws_request->setPath("/ws");
    ws_request->addHeader("Host", "localhost:" + std::to_string(port));
    std::promise<drogon::ReqResult> connected;
    ws->connectToServer(ws_request, [&connected](drogon::ReqResult result, const drogon::HttpResponsePtr&,
                                                 const drogon::WebSocketClientPtr&) { connected.set_value(result); });
    REQUIRE(connected.get_future().get() == drogon::ReqResult::Ok);
    {
        std::unique_lock lock(mutex);
        REQUIRE(cv.wait_for(lock, 5s, [&] { return !messages.empty(); }));
        CHECK(messages.front()["type"] == "hello");
    }

    auto run = cpr::Post(cpr::Url{server->url("/api/projects/uji/stages/ingest/run")}, cpr::Body{"{}"});
    REQUIRE(run.status_code == 202);
    const auto id = json::parse(run.text)["id"].get<std::string>();
    const auto job = wait_job(*server, id);
    INFO(job.dump(2));
    REQUIRE(job["status"] == "selesai");
    {
        std::unique_lock lock(mutex);
        REQUIRE(cv.wait_for(lock, 5s, [&] {
            return std::ranges::any_of(messages, [&](const json& m) {
                return m.value("job_id", "") == id && m.value("status", "") == "selesai";
            });
        }));
        CHECK(std::ranges::any_of(messages, [&](const json& m) { return m.value("type", "") == "progress"; }));
        const auto& last = messages.back();
        for (const char* key : {"type", "project", "job_id", "stage", "percent", "message", "timestamp"}) {
            CHECK(last.contains(key));
        }
    }
    ws->stop();

    // Another website cannot open the WebSocket.
    auto hijack = server->get("/ws", cpr::Header{{"Origin", "https://evil.example"},
                                                 {"Connection", "Upgrade"},
                                                 {"Upgrade", "websocket"},
                                                 {"Sec-WebSocket-Version", "13"},
                                                 {"Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ=="}});
    CHECK(hijack.status_code == 403);

    // ---- media with Range
    auto clips = json::parse(server->get("/api/projects/uji/clips").text);
    const auto proxy = clips["clips"][0]["proxy_path"].get<std::string>();
    const auto size = fs::file_size(data / "work" / "uji" / proxy);
    auto part = server->get("/media/uji/" + proxy, cpr::Header{{"Range", "bytes=0-99"}});
    CHECK(part.status_code == 206);
    CHECK(part.text.size() == 100);
    CHECK(part.header["content-range"] == "bytes 0-99/" + std::to_string(size));
    CHECK(part.header["content-type"] == "video/mp4");
    auto tail = server->get("/media/uji/" + proxy, cpr::Header{{"Range", "bytes=-10"}});
    CHECK(tail.status_code == 206);
    CHECK(tail.text.size() == 10);
    auto whole = server->get("/media/uji/" + proxy);
    CHECK(whole.status_code == 200);
    CHECK(whole.text.size() == size);
    CHECK(whole.header["accept-ranges"] == "bytes");
    auto beyond = server->get("/media/uji/" + proxy, cpr::Header{{"Range", "bytes=" + std::to_string(size) + "-"}});
    CHECK(beyond.status_code == 416);
    CHECK(beyond.header["content-range"] == "bytes */" + std::to_string(size));
    for (const char* bad :
         {"/media/uji/%2e%2e/%2e%2e/config.yaml", "/media/uji/..%2f..%2fconfig.yaml", "/media/uji/.lock",
          "/media/uji/proxy/..%5c..%5cconfig.yaml", "/media/%2e%2e/config.yaml"}) {
        INFO(bad);
        CHECK(server->get(bad).status_code == 404);
    }

    // ---- restart: a job left "berjalan" (e.g. power cut) runs again
    server->stop();
    tc::models::JobList list = tc::load_document<tc::models::JobList>(data / "work" / "uji" / "jobs.json").value();
    tc::models::Job interrupted;
    interrupted.id = "job-terputus-1";
    interrupted.project = "uji";
    interrupted.stage = "ingest";
    interrupted.rerun = true;
    interrupted.status = tc::models::JobStatus::Running;
    interrupted.created_at = "2026-12-18T10:00:00Z";
    list.jobs.push_back(interrupted);
    REQUIRE(tc::save_document(data / "work" / "uji" / "jobs.json", list));
    server = std::make_unique<Server>(data, port, false);
    const auto resumed = wait_job(*server, "job-terputus-1");
    INFO(server->log());
    CHECK(resumed["status"] == "selesai");
    CHECK(resumed["percent"] == 100.0);
}

TEST_CASE("LAN server: HTTPS with the local CA and the token", "[server]") {
    tc::test::TempDir dir;
    const auto data = dir.path() / "data";
    const int port = free_port();
    const Server server(data, port, true);
    REQUIRE(fs::exists(server.ca()));
    const auto token = server.token();
    REQUIRE(token.size() == 64);
    INFO(server.log());
    CHECK_THAT(server.log(), ContainsSubstring("/?token=" + token));
    CHECK_THAT(server.log(), ContainsSubstring("Sidik jari CA"));

    CHECK(server.get("/api/health").status_code == 401);
    CHECK(server.get("/api/health", cpr::Bearer{token}).status_code == 200);
    CHECK(server.get("/api/projects", cpr::Bearer{std::string(64, '0')}).status_code == 401);
    CHECK(server.get("/media/x/y.mp4").status_code == 401);
    CHECK(server.get("/ws").status_code == 401);

    // Opening the link from the QR code stores the token in a cookie.
    auto link = server.get("/?token=" + token, cpr::Redirect{0L, false, false, cpr::PostRedirectFlags::NONE});
    CHECK(link.status_code == 303);
    CHECK(link.header["location"] == "/");
    CHECK_THAT(link.header["set-cookie"], ContainsSubstring("HttpOnly"));
    CHECK(server.get("/api/projects", cpr::Cookies{{"tc_token", token}}).status_code == 200);
    CHECK(server.get("/api/projects?token=" + token).status_code == 200);

    // Public: the CA certificate and the frontend.
    auto ca = server.get("/ca.crt");
    CHECK(ca.status_code == 200);
    CHECK(ca.header["content-type"] == "application/x-x509-ca-cert");
    CHECK_THAT(ca.text, ContainsSubstring("BEGIN CERTIFICATE"));
    CHECK(server.get("/").status_code == 200);

    auto info = json::parse(server.get("/api/server", cpr::Bearer{token}).text);
    CHECK(info["lan"] == true);
    CHECK(info["https"] == true);
    CHECK_THAT(info["open_url"].get<std::string>(), ContainsSubstring("?token=" + token));

    // Plain HTTP and certificates from an unknown CA are refused.
    auto plain = cpr::Get(cpr::Url{"http://localhost:" + std::to_string(port) + "/api/health"}, cpr::Timeout{5s});
    CHECK(plain.status_code != 200);
    auto untrusted = cpr::Get(cpr::Url{server.url("/api/health")}, cpr::Bearer{token}, cpr::Timeout{5s});
    CHECK(untrusted.error.code != cpr::ErrorCode::OK);
}
