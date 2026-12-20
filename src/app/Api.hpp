#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "app/JobManager.hpp"
#include "app/MusicJobs.hpp"
#include "app/Pipeline.hpp"
#include "core/Config.hpp"
#include "core/Doctor.hpp"
#include "core/Paths.hpp"
#include "services/ProcessRunner.hpp"

namespace tc {

// The REST API of travelcut-server without the web framework: the server turns each HTTP
// request under /api into an ApiRequest and sends back the ApiResponse. Every endpoint can
// therefore be tested without a network.
struct ApiRequest {
    std::string method;  // GET, POST, PUT, PATCH, DELETE
    std::string path;    // decoded, without the query string
    std::map<std::string, std::string> query;
    std::string body;
};

struct ApiResponse {
    int status{200};
    std::string body;
    std::string content_type{"application/json; charset=utf-8"};
    std::map<std::string, std::string> headers;

    static ApiResponse json(int status, const nlohmann::json& value);
    // {"error": {"code", "message", "detail"}} with the HTTP status that fits the error code.
    static ApiResponse error(const Error& error);
};

int http_status(ErrorCode code);

// Facts about the running server, shown on the Settings page (LAN mode, QR codes).
struct ServerInfo {
    bool lan{false};
    bool https{false};
    int port{0};
    std::vector<std::string> urls;  // where the GUI can be opened
    std::string token;              // LAN mode only
    std::string ca_fingerprint;     // SHA-256 of the local CA
};

struct ApiDeps {
    const Paths& paths;
    JobManager& jobs;
    std::function<Result<Config>()> load_config;
    std::function<DoctorReport(const Config&)> doctor;
    std::function<std::vector<StageState>(const Config&, const std::string&, const RenderOptions&)> stage_states;
    std::function<ServerInfo()> server_info;
    std::filesystem::path home;  // for /api/fs/browse and the redaction of the diagnostic bundle
    // First-run tour: makes the example project (synthetic clips, or `samples_dir` when asked).
    std::function<Result<models::Project>(bool use_samples)> create_sample;
    std::optional<std::filesystem::path> samples_dir;
    MusicJobs* music{nullptr};         // Bank Musik worker (null: those endpoints answer 400)
    IProcessRunner* process{nullptr};  // ffmpeg for narration recordings (null: those endpoints answer 400)
};

class Api {
public:
    explicit Api(ApiDeps deps);

    ApiResponse handle(const ApiRequest& request);

    // "/api/projects/{id}" etc., for the docs test that compares with docs/openapi.yaml.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> routes() const;

private:
    using Params = std::map<std::string, std::string>;
    using Handler = std::function<ApiResponse(const ApiRequest&, const Params&)>;
    struct Route {
        std::string method;
        std::vector<std::string> parts;
        std::string pattern;
        Handler handler;
    };
    void add(std::string method, const std::string& pattern, Handler handler);
    void register_routes();
    void register_shot_routes();
    void register_format_routes();
    void register_calendar_routes();
    void register_music_routes();
    void register_studio_routes();  // narration, colour matching, brand (Fase 13)

    ApiDeps deps_;
    std::vector<Route> routes_;
};

}  // namespace tc
