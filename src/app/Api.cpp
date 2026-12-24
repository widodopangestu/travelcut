#include "app/Api.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <memory>
#include <regex>
#include <sstream>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "app/AiFeedback.hpp"
#include "app/ContentCalendar.hpp"
#include "app/JobExecutor.hpp"
#include "app/MusicBank.hpp"
#include "app/NarrationService.hpp"
#include "app/Projects.hpp"
#include "app/SampleProject.hpp"
#include "app/ServerSecurity.hpp"
#include "app/ShotJobs.hpp"
#include "app/TripData.hpp"
#include "core/Backup.hpp"
#include "core/Brand.hpp"
#include "core/Cards.hpp"
#include "core/ColorMatch.hpp"
#include "core/Diagnose.hpp"
#include "core/Document.hpp"
#include "core/JsonFile.hpp"
#include "core/MusicCatalog.hpp"
#include "core/Narration.hpp"
#include "core/PlanValidator.hpp"
#include "core/ProjectStore.hpp"
#include "core/QrCode.hpp"
#include "core/QualityChecker.hpp"
#include "core/Redact.hpp"
#include "core/Schema.hpp"
#include "core/ShotEvaluation.hpp"
#include "core/ShotTemplate.hpp"
#include "core/TimeUtil.hpp"
#include "core/Version.hpp"
#include "core/Yaml.hpp"
#include "core/YoutubeText.hpp"
#include "services/SunCalc.hpp"
#include "services/llm/ManualTasks.hpp"
#include "stages/OutputStages.hpp"
#include "stages/PlanStage.hpp"
#include "stages/QualityStage.hpp"
#include "stages/ShotStages.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace tc {

namespace {

constexpr int kOk = 200;
constexpr int kCreated = 201;
constexpr int kAccepted = 202;
constexpr std::size_t kKeptPlanVersions = 50;

std::string error_code_name(ErrorCode code) {
    switch (code) {
    case ErrorCode::InvalidArgument:
        return "invalid_argument";
    case ErrorCode::NotFound:
        return "not_found";
    case ErrorCode::Io:
        return "io";
    case ErrorCode::Parse:
        return "parse";
    case ErrorCode::Validation:
        return "validation";
    case ErrorCode::Unsupported:
        return "unsupported";
    case ErrorCode::Process:
        return "process";
    case ErrorCode::Network:
        return "network";
    case ErrorCode::Timeout:
        return "timeout";
    case ErrorCode::Cancelled:
        return "cancelled";
    case ErrorCode::Conflict:
        return "conflict";
    case ErrorCode::AwaitingAnswer:
        return "awaiting_answer";
    case ErrorCode::Internal:
        break;
    }
    return "internal";
}

std::vector<std::string> split_path(std::string_view path) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start < path.size()) {
        auto end = path.find('/', start);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        if (end > start) {
            parts.emplace_back(path.substr(start, end - start));
        }
        start = end + 1;
    }
    return parts;
}

Result<json> parse_body(const ApiRequest& r) {
    if (r.body.empty()) {
        return json::object();
    }
    auto body = json::parse(r.body, nullptr, false);
    if (body.is_discarded()) {
        return make_error(ErrorCode::Parse, "Isi permintaan bukan JSON yang valid.");
    }
    return body;
}

template <class T>
ApiResponse from(const Result<T>& result, int status = kOk) {
    if (!result) {
        return ApiResponse::error(result.error());
    }
    return ApiResponse::json(status, json(*result));
}

// A new job: the job itself plus "job_id", as the endpoint table in DESIGN promises.
ApiResponse accepted(const Result<models::Job>& job) {
    if (!job) {
        return ApiResponse::error(job.error());
    }
    json out = *job;
    out["job_id"] = job->id;
    return ApiResponse::json(kAccepted, out);
}

ApiResponse not_found(const std::string& what) {
    return ApiResponse::error(Error{ErrorCode::NotFound, what, {}});
}

template <class T>
ApiResponse document(const fs::path& file, const std::string& missing) {
    auto doc = load_document<T>(file);
    if (!doc && doc.error().code == ErrorCode::NotFound) {
        return not_found(missing);
    }
    return from(doc);
}

std::string query_value(const ApiRequest& r, const std::string& key) {
    const auto it = r.query.find(key);
    return it == r.query.end() ? std::string() : it->second;
}

bool truthy(const json& body, const char* key) {
    const auto it = body.find(key);
    return it != body.end() && it->is_boolean() && it->get<bool>();
}

std::optional<std::string> optional_string(const json& body, const char* key) {
    const auto it = body.find(key);
    if (it == body.end() || !it->is_string() || it->get_ref<const std::string&>().empty()) {
        return std::nullopt;
    }
    return it->get<std::string>();
}

json issue_json(const PlanIssue& issue) {
    json j = {{"level", issue.level == IssueLevel::Error ? "error" : "peringatan"}, {"message", issue.message}};
    if (!issue.section_id.empty()) {
        j["section"] = issue.section_id;
    }
    if (issue.segment >= 0) {
        j["segment"] = issue.segment;
    }
    return j;
}

json issues_json(const std::vector<PlanIssue>& issues) {
    json out = json::array();
    for (const auto& i : issues) {
        out.push_back(issue_json(i));
    }
    return out;
}

fs::path plan_history_dir(const Paths& paths, const std::string& project, const std::string& format) {
    return paths.project_dir(project) / "history" / ("edit_plan." + format);
}

// Saves the current plan into history/ before it is replaced; keeps the newest versions.
void archive_plan(const fs::path& current, const fs::path& history_dir) {
    std::error_code ec;
    if (!fs::exists(current, ec)) {
        return;
    }
    fs::create_directories(history_dir, ec);
    std::string stamp;
    for (const char c : now_iso8601_utc()) {
        if (c != '-' && c != ':') {
            stamp += c;
        }
    }
    auto target = history_dir / (stamp + ".json");
    for (int k = 2; fs::exists(target, ec); ++k) {
        target = history_dir / std::format("{}-{}.json", stamp, k);
    }
    fs::copy_file(current, target, ec);
    std::vector<fs::path> versions;
    for (const auto& e : fs::directory_iterator(history_dir, ec)) {
        if (e.path().extension() == ".json") {
            versions.push_back(e.path());
        }
    }
    std::ranges::sort(versions);
    while (versions.size() > kKeptPlanVersions) {
        fs::remove(versions.front(), ec);
        versions.erase(versions.begin());
    }
}

std::optional<models::Theme> parse_theme(const std::string& text) {
    if (text == "pantai") {
        return models::Theme::Beach;
    }
    if (text == "pegunungan" || text == "gunung") {
        return models::Theme::Mountain;
    }
    if (text == "lainnya" || text.empty()) {
        return models::Theme::Other;
    }
    return std::nullopt;
}

bool is_video_file(const fs::path& file) {
    static const std::array kExt = {".mp4", ".mov", ".m4v", ".mts", ".m2ts", ".avi", ".mkv", ".insv", ".lrv"};
    auto ext = file.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return std::ranges::find(kExt, ext) != kExt.end();
}

}  // namespace

// ---------------------------------------------------------------- responses

ApiResponse ApiResponse::json(int status, const nlohmann::json& value) {
    ApiResponse r;
    r.status = status;
    r.body = value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    return r;
}

int http_status(ErrorCode code) {
    constexpr int kBadRequest = 400;
    constexpr int kNotFound = 404;
    constexpr int kConflict = 409;
    constexpr int kUnprocessable = 422;
    constexpr int kServerError = 500;
    constexpr int kBadGateway = 502;
    constexpr int kGatewayTimeout = 504;
    switch (code) {
    case ErrorCode::InvalidArgument:
    case ErrorCode::Parse:
    case ErrorCode::Unsupported:
        return kBadRequest;
    case ErrorCode::NotFound:
        return kNotFound;
    case ErrorCode::Validation:
        return kUnprocessable;
    case ErrorCode::Conflict:
    case ErrorCode::Cancelled:
    case ErrorCode::AwaitingAnswer:
        return kConflict;
    case ErrorCode::Network:
        return kBadGateway;
    case ErrorCode::Timeout:
        return kGatewayTimeout;
    case ErrorCode::Io:
    case ErrorCode::Process:
    case ErrorCode::Internal:
        break;
    }
    return kServerError;
}

ApiResponse ApiResponse::error(const Error& e) {
    nlohmann::json body = {{"code", error_code_name(e.code)}, {"message", e.message}};
    if (!e.detail.empty()) {
        body["detail"] = e.detail;
    }
    return json(http_status(e.code), {{"error", body}});
}

// ---------------------------------------------------------------- routing

Api::Api(ApiDeps deps) : deps_(std::move(deps)) {
    register_routes();
}

void Api::add(std::string method, const std::string& pattern, Handler handler) {
    routes_.push_back({std::move(method), split_path(pattern), pattern, std::move(handler)});
}

std::vector<std::pair<std::string, std::string>> Api::routes() const {
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(routes_.size());
    for (const auto& r : routes_) {
        out.emplace_back(r.method, r.pattern);
    }
    return out;
}

ApiResponse Api::handle(const ApiRequest& request) {
    const auto parts = split_path(request.path);
    bool path_matched = false;
    for (const auto& route : routes_) {
        if (route.parts.size() != parts.size()) {
            continue;
        }
        Params params;
        bool match = true;
        for (std::size_t i = 0; i < parts.size() && match; ++i) {
            const auto& want = route.parts[i];
            if (want.size() > 2 && want.front() == '{' && want.back() == '}') {
                params[want.substr(1, want.size() - 2)] = parts[i];
            } else {
                match = want == parts[i];
            }
        }
        if (!match) {
            continue;
        }
        path_matched = true;
        if (route.method != request.method) {
            continue;
        }
        // Every {id} names a project folder: check it before anything touches the disk.
        if (const auto id = params.find("id"); id != params.end() && request.path.starts_with("/api/projects/")) {
            if (auto valid = validate_project_id(id->second); !valid) {
                return ApiResponse::error(valid.error());
            }
        }
        try {
            return route.handler(request, params);
        } catch (const std::exception& e) {
            return ApiResponse::error(
                Error{ErrorCode::Internal, "Terjadi kesalahan tak terduga di server. Lihat log server.", e.what()});
        }
    }
    if (path_matched) {
        constexpr int kMethodNotAllowed = 405;
        return ApiResponse::json(
            kMethodNotAllowed,
            {{"error",
              {{"code", "method_not_allowed"}, {"message", "Metode " + request.method + " tidak didukung di sini."}}}});
    }
    return not_found("Alamat API " + request.path + " tidak ada.");
}

namespace {

bool user_format_id(const std::string& id) {
    static const std::regex kId("^[a-z0-9][a-z0-9_]{0,40}$");
    return std::regex_match(id, kId);
}

// The format document as stored: the user's file if present, else the built-in one.
Result<json> format_document(const Paths& paths, const std::string& id) {
    const auto user_file = paths.data_dir() / "formats" / (id + ".yaml");
    if (fs::exists(user_file)) {
        auto text = read_text_file(user_file);
        if (!text) {
            return tl::unexpected(text.error());
        }
        return yaml_to_json(*text, user_file.string());
    }
    return default_format_document(id);
}

json format_issues(const std::string& id, const json& doc) {
    json issues = json::array();
    if (auto valid = SchemaRegistry::builtin().validate("format", doc, "format " + id); valid) {
        for (const auto& i : validate_format(doc.get<VideoFormat>())) {
            issues.push_back({{"field", i.field}, {"message", i.message}});
        }
        return issues;
    }
    auto parsed = parse_format(doc, "format " + id);
    if (!parsed) {
        std::istringstream lines(parsed.error().detail);
        std::string line;
        while (std::getline(lines, line)) {
            if (line.starts_with("- ")) {
                issues.push_back({{"field", ""}, {"message", line.substr(2)}});
            }
        }
        if (issues.empty()) {
            issues.push_back({{"field", ""}, {"message", parsed.error().message}});
        }
    }
    return issues;
}

json window_json(const std::optional<SunWindow>& w) {
    if (!w) {
        return nullptr;
    }
    return {{"start", clock_text(w->start_min)}, {"end", clock_text(w->end_min)}};
}

}  // namespace

// Content calendar, work time and the 3-monthly family review (Fase 10).
namespace {

json music_job_json(const MusicJobState& s) {
    json out = {{"running", s.running},
                {"kind", s.kind},
                {"track", s.track},
                {"percent", s.percent},
                {"message", s.message},
                {"last_kind", s.last_kind},
                {"last_ok", s.last_ok},
                {"last_message", s.last_message},
                {"finished_at", s.finished_at}};
    return out;
}

}  // namespace

namespace {

constexpr std::size_t kMaxBrandVideoBytes = 200ULL * 1024 * 1024;
constexpr std::size_t kMaxBrandImageBytes = 20ULL * 1024 * 1024;
constexpr std::size_t kMaxFontBytes = 30ULL * 1024 * 1024;
constexpr std::size_t kMaxLicenseBytes = 512ULL * 1024;
constexpr int kPreviewWidth = 640;

template <class E>
Result<E> enum_query(const ApiRequest& r, const std::string& key, E fallback, const std::string& what) {
    const auto text = query_value(r, key);
    if (text.empty()) {
        return fallback;
    }
    const json j = text;
    const E value = j.get<E>();
    if (json(value) != j) {
        return make_error(ErrorCode::InvalidArgument, what + " \"" + text + "\" tidak dikenal.");
    }
    return value;
}

std::string media_url(const std::string& project, const std::string& relative) {
    return "/media/" + project + "/" + relative;
}

json take_json(const std::string& project, const models::NarrationTake& t) {
    json j = t;
    j["slot_label"] = narration_slot_label(t.slot);
    j["url"] = media_url(project, t.processed_file);
    j["raw_url"] = media_url(project, t.raw_file);
    return j;
}

bool rnnoise_available(const Paths& paths) {
    std::error_code ec;
    return std::ranges::any_of(fs::directory_iterator(paths.models_dir(), ec),
                               [](const fs::directory_entry& e) { return e.path().extension() == ".rnnn"; });
}

json narration_overview(const Paths& paths, const std::string& project, const std::string& format) {
    json out = {{"takes", json::array()}, {"rnnoise_available", rnnoise_available(paths)}, {"sections", json::array()}};
    auto list = load_narration(paths, project);
    if (list) {
        if (const auto& reference = list->reference_lufs) {
            out["reference_lufs"] = *reference;
        }
        for (const auto& t : list->takes) {
            out["takes"].push_back(take_json(project, t));
        }
    }
    auto inputs = load_plan_inputs(paths, project, format);
    if (!inputs) {
        return out;
    }
    out["format"] = inputs->output;
    auto plan = load_document<models::EditPlan>(inputs->plan_file(paths));
    if (!plan) {
        return out;
    }
    for (const auto& section : plan->sections) {
        json segs = json::array();
        for (const auto& seg : section.segments) {
            segs.push_back({{"id", seg.id},
                            {"kind", seg.kind},
                            {"clip_id", seg.clip_id},
                            {"length_s", seg.end_s - seg.start_s},
                            {"narration_id", seg.narration_id.value_or("")}});
        }
        out["sections"].push_back({{"id", section.id}, {"title", section.title}, {"segments", std::move(segs)}});
    }
    for (auto& t : out["takes"]) {
        if (const auto place = narration_place(*plan, t.at("id").get<std::string>())) {
            t["place"] = {{"section_id", place->section_id}, {"position", place->position}};
        }
    }
    return out;
}

json color_json(const std::string& project, const models::ColorMatch& match) {
    json out = match;
    out["active"] = color_match_active(match);
    for (auto& d : out["devices"]) {
        const auto* device = device_color(match, d.at("device").get<std::string>());
        d["filter"] = device != nullptr ? color_fix_filter(*device) : "";
    }
    out["preview_base"] = media_url(project, "color/");
    return out;
}

// One sharp keyframe per camera, before and after its correction, as JPEGs in work/<p>/color/.
Result<json> make_color_previews(const Paths& paths, const std::string& project, const models::ColorMatch& match) {
    auto clips = load_document<models::ClipList>(paths.project_file(project, "clips.json"));
    auto scenes = load_document<models::SceneList>(paths.project_file(project, "scenes.json"));
    if (!clips || !scenes) {
        return make_error(ErrorCode::NotFound, "Analisis footage belum ada. Jalankan tahap analisis dulu.");
    }
    const auto dir = paths.project_dir(project) / "color";
    std::error_code ec;
    fs::create_directories(dir, ec);
    json out = json::array();
    const auto groups = frames_per_device(*clips, *scenes, paths.project_dir(project));
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto& g = groups[i];
        const auto* device = device_color(match, g.device);
        if (g.frames.empty() || device == nullptr) {
            continue;
        }
        cv::Mat frame = cv::imread(g.frames[g.frames.size() / 2].string());
        if (frame.empty()) {
            continue;
        }
        if (frame.cols > kPreviewWidth) {
            cv::resize(frame, frame, cv::Size(kPreviewWidth, std::max(1, frame.rows * kPreviewWidth / frame.cols)), 0,
                       0, cv::INTER_AREA);
        }
        const auto before = std::format("perangkat-{}-sebelum.jpg", i + 1);
        const auto after = std::format("perangkat-{}-sesudah.jpg", i + 1);
        const auto fixed = color_match_active(match) ? apply_color_fix(frame, *device) : frame;
        if (!cv::imwrite((dir / before).string(), frame) || !cv::imwrite((dir / after).string(), fixed)) {
            return make_error(ErrorCode::Io, "Pratinjau warna tidak bisa disimpan di " + dir.string() + ".");
        }
        out.push_back({{"device", g.device},
                       {"before", media_url(project, "color/" + before)},
                       {"after", media_url(project, "color/" + after)}});
    }
    return out;
}

bool png_bytes(std::string_view bytes) {
    return bytes.starts_with("\x89PNG\r\n\x1a\n");
}

json brand_json(const Paths& paths, const Result<json>& style) {
    const auto brand = scan_brand(paths.brand_dir());
    const auto url = [](const std::optional<fs::path>& f) -> json {
        if (!f) {
            return nullptr;
        }
        return "/media/" + std::string(kBrandMediaFolder) + "/" + f->filename().string();
    };
    json fonts = json::array();
    for (const auto& f : brand.fonts) {
        fonts.push_back({{"name", f.name},
                         {"license", f.license},
                         {"license_file", f.license_file ? f.license_file->filename().string() : ""},
                         {"usable", f.usable()},
                         {"problem", f.problem}});
    }
    json out = {{"folder", paths.brand_dir().string()},
                {"logo", url(brand.logo)},
                {"intro", url(brand.intro)},
                {"outro", url(brand.outro)},
                {"end_screen", url(brand.end_screen)},
                {"fonts", std::move(fonts)}};
    if (style) {
        out["style_fonts"] = style->value("fonts", json::object());
        out["colors"] = style->value("colors", json::object());
    }
    return out;
}

// Removes intro.* (or outro.*) in every container, so only the new file is used.
void remove_brand_video(const fs::path& dir, const std::string& stem) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (e.path().stem() == stem) {
            fs::remove(e.path(), ec);
        }
    }
}

}  // namespace

void Api::register_studio_routes() {
    const Paths& paths = deps_.paths;

    // ---- narration
    add("GET", "/api/projects/{id}/narration", [&paths](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        return ApiResponse::json(kOk, narration_overview(paths, p.at("id"), query_value(r, "format")));
    });
    add("POST", "/api/projects/{id}/narration", [this, &paths](const ApiRequest& r, const Params& p) {
        if (deps_.process == nullptr) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument, "Perekaman narasi tidak tersedia.", {}});
        }
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto slot = enum_query(r, "slot", models::NarrationSlot::Other, "Tempat narasi");
        auto filter = enum_query(r, "filter", models::NoiseFilter::Afftdn, "Filter suara");
        if (!slot || !filter) {
            return ApiResponse::error(!slot ? slot.error() : filter.error());
        }
        const NarrationInput input{*slot, query_value(r, "label"), *filter, query_value(r, "ext")};
        auto take = add_narration(paths, *config, *deps_.process, p.at("id"), input, r.body);
        if (!take) {
            return ApiResponse::error(take.error());
        }
        return ApiResponse::json(kCreated, take_json(p.at("id"), *take));
    });
    add("POST", "/api/projects/{id}/narration/{take}/reprocess", [this, &paths](const ApiRequest& r, const Params& p) {
        if (deps_.process == nullptr) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument, "Perekaman narasi tidak tersedia.", {}});
        }
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        const json filter_json = body->value("filter", std::string("afftdn"));
        const auto filter = filter_json.get<models::NoiseFilter>();
        if (json(filter) != filter_json) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument, "Filter suara tidak dikenal.", {}});
        }
        auto take = reprocess_narration(paths, *config, *deps_.process, p.at("id"), p.at("take"), filter);
        if (!take) {
            return ApiResponse::error(take.error());
        }
        return ApiResponse::json(kOk, take_json(p.at("id"), *take));
    });
    add("DELETE", "/api/projects/{id}/narration/{take}", [&paths](const ApiRequest&, const Params& p) {
        if (auto deleted = delete_narration(paths, p.at("id"), p.at("take")); !deleted) {
            return ApiResponse::error(deleted.error());
        }
        return ApiResponse::json(kOk, {{"deleted", p.at("take")}});
    });
    add("PUT", "/api/projects/{id}/narration/{take}/place", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        NarrationPlacement placement;
        placement.format = body->value("format", std::string());
        placement.section_id = optional_string(*body, "section_id");
        if (const auto it = body->find("position"); it != body->end() && it->is_number_unsigned()) {
            placement.position = it->get<std::size_t>();
        }
        placement.clip_id = optional_string(*body, "clip_id");
        if (const auto it = body->find("start_s"); it != body->end() && it->is_number()) {
            placement.start_s = it->get<double>();
        }
        auto check = place_narration_take(paths, p.at("id"), p.at("take"), placement);
        if (!check) {
            return ApiResponse::error(check.error());
        }
        return ApiResponse::json(kOk, {{"plan", check->plan}, {"issues", issues_json(check->issues)}});
    });
    add("DELETE", "/api/projects/{id}/narration/{take}/place", [&paths](const ApiRequest& r, const Params& p) {
        auto check = unplace_narration_take(paths, p.at("id"), p.at("take"), query_value(r, "format"));
        if (!check) {
            return ApiResponse::error(check.error());
        }
        return ApiResponse::json(kOk, {{"plan", check->plan}, {"issues", issues_json(check->issues)}});
    });

    // ---- colour matching between cameras
    add("GET", "/api/projects/{id}/color", [&paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto match = ensure_color_match(paths, p.at("id"));
        if (!match) {
            return ApiResponse::error(match.error());
        }
        return ApiResponse::json(kOk, color_json(p.at("id"), *match));
    });
    add("PATCH", "/api/projects/{id}/color", [&paths](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        if (truthy(*body, "remeasure")) {
            if (auto again = ensure_color_match(paths, p.at("id"), true); !again) {
                return ApiResponse::error(again.error());
            }
        }
        std::optional<bool> enabled;
        if (const auto it = body->find("enabled"); it != body->end() && it->is_boolean()) {
            enabled = it->get<bool>();
        }
        auto match = update_color_match(paths, p.at("id"), enabled, optional_string(*body, "reference_device"));
        if (!match) {
            return ApiResponse::error(match.error());
        }
        return ApiResponse::json(kOk, color_json(p.at("id"), *match));
    });
    add("POST", "/api/projects/{id}/color/preview", [&paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto match = ensure_color_match(paths, p.at("id"));
        if (!match) {
            return ApiResponse::error(match.error());
        }
        auto previews = make_color_previews(paths, p.at("id"), *match);
        if (!previews) {
            return ApiResponse::error(previews.error());
        }
        return ApiResponse::json(kOk, {{"previews", *previews}, {"active", color_match_active(*match)}});
    });

    // ---- brand folder
    add("GET", "/api/brand", [&paths](const ApiRequest&, const Params&) {
        return ApiResponse::json(
            kOk, brand_json(paths, load_settings_json(paths.style_file(), "style", "style.yaml", kStyleVersion)));
    });
    add("POST", "/api/brand/{kind}", [&paths](const ApiRequest& r, const Params& p) {
        const auto& kind = p.at("kind");
        const auto dir = paths.brand_dir();
        std::error_code ec;
        fs::create_directories(dir / "fonts", ec);
        const auto refuse = [](const std::string& message) {
            return ApiResponse::error(Error{ErrorCode::Validation, message, {}});
        };
        if (r.body.empty()) {
            return refuse("File kosong. Pilih file lagi.");
        }
        fs::path target;
        if (kind == "logo" || kind == "end_screen") {
            if (!png_bytes(r.body) || r.body.size() > kMaxBrandImageBytes) {
                return refuse(
                    "Logo dan latar end screen harus file PNG (paling besar 20 MB). Logo sebaiknya PNG "
                    "dengan latar transparan.");
            }
            target = dir / (kind + ".png");
        } else if (kind == "intro" || kind == "outro") {
            std::string ext = query_value(r, "ext");
            std::ranges::transform(ext, ext.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext != "mov" && ext != "webm" && ext != "mp4" && ext != "mkv") {
                return refuse("Intro dan outro harus video .mov, .webm, .mp4, atau .mkv.");
            }
            if (r.body.size() > kMaxBrandVideoBytes) {
                return refuse("Video brand paling besar 200 MB. Pendekkan atau kecilkan videonya.");
            }
            remove_brand_video(dir, kind);
            target = dir / (kind + "." + ext);
        } else if (kind == "font_license") {
            const auto font = query_value(r, "font");
            if (!valid_font_file_name(font)) {
                return refuse("Nama file font tidak valid. Pakai file .ttf atau .otf.");
            }
            if (r.body.size() > kMaxLicenseBytes || recognize_font_license(r.body).empty()) {
                return refuse(
                    "File ini tidak dikenali sebagai lisensi bebas (misalnya SIL Open Font License). "
                    "Unggah file OFL.txt yang ikut di unduhan font.");
            }
            target = dir / "fonts" / (fs::path(font).stem().string() + ".license.txt");
        } else if (kind == "font") {
            const auto name = query_value(r, "name");
            if (!valid_font_file_name(name)) {
                return refuse("Nama file font tidak valid. Pakai file .ttf atau .otf tanpa folder.");
            }
            if (r.body.size() > kMaxFontBytes) {
                return refuse("File font terlalu besar.");
            }
            target = dir / "fonts" / name;
            if (!find_font_license(target, dir / "fonts")) {
                return refuse("Font " + name +
                              " ditolak: unggah dulu file lisensinya (OFL.txt dari situs font itu). Hanya font "
                              "berlisensi bebas yang boleh dipakai di video.");
            }
        } else {
            return not_found("Jenis file brand \"" + kind + "\" tidak dikenal.");
        }
        if (auto saved = write_text_file_atomic(target, r.body); !saved) {
            return ApiResponse::error(saved.error());
        }
        return ApiResponse::json(
            kCreated, brand_json(paths, load_settings_json(paths.style_file(), "style", "style.yaml", kStyleVersion)));
    });
    add("DELETE", "/api/brand/{kind}", [&paths](const ApiRequest& r, const Params& p) {
        const auto& kind = p.at("kind");
        const auto dir = paths.brand_dir();
        std::error_code ec;
        if (kind == "logo" || kind == "end_screen") {
            fs::remove(dir / (kind + ".png"), ec);
        } else if (kind == "intro" || kind == "outro") {
            remove_brand_video(dir, kind);
        } else if (kind == "font") {
            const auto brand = scan_brand(dir);
            const auto* font = find_font(brand, query_value(r, "name"));
            if (font == nullptr) {
                return not_found("Font " + query_value(r, "name") + " tidak ada di folder brand.");
            }
            fs::remove(font->path, ec);
            // Its own licence file goes too; a shared OFL.txt stays for the other fonts.
            for (const auto* suffix : {".license.txt", ".ofl.txt", ".license"}) {
                fs::remove(font->path.parent_path() / (font->path.stem().string() + suffix), ec);
            }
        } else {
            return not_found("Jenis file brand \"" + kind + "\" tidak dikenal.");
        }
        return ApiResponse::json(
            kOk, brand_json(paths, load_settings_json(paths.style_file(), "style", "style.yaml", kStyleVersion)));
    });
}

void Api::register_music_routes() {
    const Paths& paths = deps_.paths;
    add("GET", "/api/music", [this, &paths](const ApiRequest&, const Params&) {
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto library = load_music_library(paths);
        if (!library) {
            return ApiResponse::error(library.error());
        }
        models::MusicHistory history;
        if (auto loaded = load_document<models::MusicHistory>(paths.music_history_file())) {
            history = std::move(*loaded);
        }
        const auto stock = music_stock(paths, *library, history, config->music);
        json tracks = json::array();
        for (std::size_t i = 0; i < library->tracks.size(); ++i) {
            const auto& t = library->tracks[i];
            const auto license = check_license(paths, t);
            const auto& use = stock.usage[i];
            std::error_code ec;
            json j = t;
            j["source_label"] = source_label(t);
            j["usable"] = license.complete() && fs::is_regular_file(music_file_path(paths, t.file), ec);
            j["file_exists"] = fs::is_regular_file(music_file_path(paths, t.file), ec);
            j["license_missing"] = license.missing;
            j["license_warnings"] = license.warnings;
            j["usage"] = {{"uses", use.uses}, {"projects", use.projects}, {"overused", use.overused}};
            if (use.last_used) {
                j["usage"]["last_used"] = *use.last_used;
            }
            tracks.push_back(std::move(j));
        }
        json moods = json::array();
        for (const auto& m : stock.moods) {
            moods.push_back({{"id", m.mood},
                             {"label", m.label},
                             {"usable", m.usable},
                             {"incomplete", m.incomplete},
                             {"target", m.target},
                             {"short_by", m.short_by}});
        }
        json inbox = json::array();
        for (const auto& f : list_inbox(paths)) {
            inbox.push_back({{"name", f.name}, {"size", f.size}, {"settling", f.settling}, {"song", f.song}});
        }
        json sources = json::array();
        for (const auto source :
             {models::MusicSource::YoutubeAudioLibrary, models::MusicSource::Ncs, models::MusicSource::Pixabay,
              models::MusicSource::Fma, models::MusicSource::Incompetech, models::MusicSource::Other}) {
            sources.push_back({{"id", source}, {"label", source_label(source)}});
        }
        auto search = load_song_search(paths);
        json out = {{"schema_version", models::DocumentTraits<models::MusicLibrary>::version},
                    {"tracks", std::move(tracks)},
                    {"stock",
                     {{"moods", std::move(moods)},
                      {"usable", stock.usable},
                      {"incomplete", stock.incomplete},
                      {"untagged", stock.untagged}}},
                    {"moods", config->music.moods},
                    {"story_parts", config->music.story_parts},
                    {"sources", std::move(sources)},
                    {"inbox", std::move(inbox)},
                    {"inbox_folder", (paths.music_dir() / "inbox").string()},
                    {"suggestions", search && *search ? json(**search) : json(nullptr)}};
        if (deps_.music != nullptr) {
            out["job"] = music_job_json(deps_.music->state());
        }
        return ApiResponse::json(kOk, out);
    });
    const auto submit = [this](MusicTask task) {
        if (deps_.music == nullptr) {
            return ApiResponse::error(Error{ErrorCode::Unsupported, "Bank Musik tidak tersedia di server ini.", ""});
        }
        if (auto queued = deps_.music->submit(std::move(task)); !queued) {
            return ApiResponse::error(queued.error());
        }
        return ApiResponse::json(kAccepted, music_job_json(deps_.music->state()));
    };
    add("POST", "/api/music/import",
        [submit](const ApiRequest&, const Params&) { return submit({std::string(kMusicImport), ""}); });
    add("POST", "/api/music/suggestions",
        [submit](const ApiRequest&, const Params&) { return submit({std::string(kMusicSuggest), ""}); });
    add("POST", "/api/music/{id}/label", [&paths, submit](const ApiRequest&, const Params& p) {
        auto library = load_music_library(paths);
        if (!library) {
            return ApiResponse::error(library.error());
        }
        if (std::ranges::find(library->tracks, p.at("id"), &models::MusicTrack::id) == library->tracks.end()) {
            return ApiResponse::error(
                Error{ErrorCode::NotFound, "Lagu \"" + p.at("id") + "\" tidak ada di Bank Musik.", ""});
        }
        return submit({std::string(kMusicRetag), p.at("id")});
    });
    add("POST", "/api/music/upload", [&paths](const ApiRequest& r, const Params&) {
        auto saved = save_to_inbox(paths, query_value(r, "name"), r.body);
        if (!saved) {
            return ApiResponse::error(saved.error());
        }
        return ApiResponse::json(kCreated, {{"name", *saved}});
    });
    add("PATCH", "/api/music/{id}", [this, &paths](const ApiRequest& r, const Params& p) {
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        return from(update_track(paths, *config, p.at("id"), *body));
    });
    add("PUT", "/api/music/{id}/proof", [&paths](const ApiRequest& r, const Params& p) {
        return from(save_proof(paths, p.at("id"), query_value(r, "name"), r.body));
    });
}

void Api::register_calendar_routes() {
    const Paths& paths = deps_.paths;
    // The browser sends its own date (?today=), so "today" is the family's day, not the server's.
    const auto today_of = [](const ApiRequest& r) -> Result<std::string> {
        auto given = query_value(r, "today");
        if (given.empty()) {
            return today_local();
        }
        if (!parse_day(given)) {
            return make_error(ErrorCode::InvalidArgument, "Tanggal \"" + given + "\" harus berformat TTTT-BB-HH.");
        }
        return given;
    };
    add("GET", "/api/calendar", [this, &paths, today_of](const ApiRequest& r, const Params&) {
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto today = today_of(r);
        if (!today) {
            return ApiResponse::error(today.error());
        }
        auto view = load_calendar(paths, config->calendar, *today, query_value(r, "month"));
        if (!view) {
            return ApiResponse::error(view.error());
        }
        json out = *view;
        out["work"] = load_work_overview(paths, config->calendar);
        out["steps"] = work_steps();
        return ApiResponse::json(kOk, out);
    });
    add("PATCH", "/api/projects/{id}", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        return from(change_project_plan(paths, p.at("id"), *body));
    });
    add("GET", "/api/projects/{id}/worklog", [&paths](const ApiRequest&, const Params& p) {
        auto project = load_project(paths, p.at("id"));
        if (!project) {
            return ApiResponse::error(project.error());
        }
        auto log = load_work_log(paths, project->id);
        if (!log) {
            return ApiResponse::error(log.error());
        }
        json out = *log;
        out["summary"] = summarize_work(*project, *log);
        out["steps"] = work_steps();
        return ApiResponse::json(kOk, out);
    });
    add("POST", "/api/projects/{id}/worklog", [&paths, today_of](const ApiRequest& r, const Params& p) {
        auto project = load_project(paths, p.at("id"));
        if (!project) {
            return ApiResponse::error(project.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        auto today = today_of(r);
        if (!today) {
            return ApiResponse::error(today.error());
        }
        const auto number = [&](const char* key) {
            const auto it = body->find(key);
            return it != body->end() && it->is_number() ? it->get<double>() : 0.0;
        };
        const std::string step = body->value("step", "");
        Result<models::WorkLog> log = make_error(ErrorCode::InvalidArgument, "");
        if (body->value("source", "manual") == "otomatis") {
            log = add_active_time(paths, project->id, step, number("seconds"), *today);
        } else {
            log = add_manual_work(paths, project->id,
                                  {step, number("minutes"), body->value("date", *today), body->value("note", ""),
                                   models::WorkSource::Manual});
        }
        if (!log) {
            return ApiResponse::error(log.error());
        }
        return ApiResponse::json(kOk, {{"summary", summarize_work(*project, *log)}});
    });
    add("GET", "/api/reviews", [this, &paths, today_of](const ApiRequest& r, const Params&) {
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto today = today_of(r);
        if (!today) {
            return ApiResponse::error(today.error());
        }
        auto list = load_reviews(paths);
        if (!list) {
            return ApiResponse::error(list.error());
        }
        auto period = current_review_period(paths, config->calendar, *today);
        if (!period) {
            return ApiResponse::error(period.error());
        }
        return ApiResponse::json(kOk, {{"reviews", list->reviews}, {"current", *period}});
    });
    add("POST", "/api/reviews", [this, &paths, today_of](const ApiRequest& r, const Params&) {
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        auto today = today_of(r);
        if (!today) {
            return ApiResponse::error(today.error());
        }
        ReviewAnswers answers;
        const auto fun = body->value("still_fun", "");
        if (fun == "ya" || fun == "lumayan" || fun == "tidak") {
            answers.still_fun = json(fun).get<models::FunAnswer>();
        } else {
            return ApiResponse::error(Error{
                ErrorCode::InvalidArgument, "Pilih jawaban \"masih menyenangkan?\": ya, lumayan, atau tidak.", {}});
        }
        answers.keep = body->value("keep", "");
        answers.change = body->value("change", "");
        answers.notes = body->value("notes", "");
        return from(save_review(paths, config->calendar, answers, *today), kCreated);
    });
}

// Video formats, project outputs, costs, kids' rating, location library, sun times (Fase 9).
void Api::register_format_routes() {
    const Paths& paths = deps_.paths;

    add("GET", "/api/formats", [&paths](const ApiRequest&, const Params&) {
        json out = json::array();
        for (const auto& id : format_ids(paths)) {
            json item = {{"id", id}, {"builtin", default_format_document(id).has_value()}};
            item["customized"] = fs::exists(paths.data_dir() / "formats" / (id + ".yaml")) &&
                                 (!item["builtin"].get<bool>() || format_document(paths, id).value_or(json()) !=
                                                                      default_format_document(id).value_or(json()));
            if (auto f = load_format(paths, id)) {
                item.update({{"name", f->name},
                             {"aspect", f->aspect},
                             {"outputs", f->outputs},
                             {"target_duration_s", f->target_duration_s},
                             {"valid", true}});
            } else {
                item.update({{"name", id}, {"valid", false}, {"error", f.error().message}});
            }
            out.push_back(item);
        }
        return ApiResponse::json(kOk, out);
    });
    add("GET", "/api/formats/{format}", [&paths](const ApiRequest&, const Params& p) {
        const auto& id = p.at("format");
        if (!user_format_id(id)) {
            return not_found("Format " + id + " tidak ada.");
        }
        auto doc = format_document(paths, id);
        if (!doc) {
            return ApiResponse::error(doc.error());
        }
        return ApiResponse::json(kOk, {{"format", *doc},
                                       {"builtin", default_format_document(id).has_value()},
                                       {"issues", format_issues(id, *doc)}});
    });
    add("PUT", "/api/formats/{format}", [&paths](const ApiRequest& r, const Params& p) {
        const auto& id = p.at("format");
        if (!user_format_id(id)) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument,
                                            "Id format hanya boleh huruf kecil, angka, dan garis bawah (maks. 41).",
                                            {}});
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        if (auto saved = save_format(paths, id, *body); !saved) {
            return ApiResponse::error(saved.error());
        }
        return ApiResponse::json(
            kOk, {{"format", *body}, {"builtin", default_format_document(id).has_value()}, {"issues", json::array()}});
    });
    add("DELETE", "/api/formats/{format}", [&paths](const ApiRequest&, const Params& p) {
        const auto& id = p.at("format");
        const auto file = paths.data_dir() / "formats" / (id + ".yaml");
        if (!user_format_id(id) || !fs::exists(file)) {
            return not_found("Format " + id + " tidak punya file sendiri.");
        }
        const bool builtin = default_format_document(id).has_value();
        if (!builtin) {
            for (const auto& project : list_projects(paths)) {
                if (project.format == id ||
                    std::ranges::find(project.extra_formats, id) != project.extra_formats.end()) {
                    return ApiResponse::error(Error{
                        ErrorCode::Conflict,
                        "Format " + id + " masih dipakai proyek " + project.id + ". Ganti format proyek itu dulu.",
                        {}});
                }
            }
        }
        std::error_code ec;
        fs::remove(file, ec);
        if (ec) {
            return ApiResponse::error(Error{ErrorCode::Io, "File format tidak bisa dihapus.", ec.message()});
        }
        return ApiResponse::json(kOk, {{"id", id}, {"reset", builtin}});
    });
    add("PATCH", "/api/projects/{id}/formats", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        auto current = load_project(paths, p.at("id"));
        if (!current) {
            return ApiResponse::error(current.error());
        }
        std::vector<std::string> extras = current->extra_formats;
        if (body->contains("extra_formats")) {
            extras.clear();
            for (const auto& e : body->at("extra_formats")) {
                if (!e.is_string()) {
                    return ApiResponse::error(
                        Error{ErrorCode::InvalidArgument, "extra_formats harus daftar id format.", {}});
                }
                extras.push_back(e.get<std::string>());
            }
        }
        return from(change_project_formats(paths, p.at("id"), body->value("format", current->format), extras));
    });
    add("GET", "/api/projects/{id}/outputs", [&paths](const ApiRequest&, const Params& p) {
        auto outputs = select_outputs(paths, p.at("id"), "");
        if (!outputs) {
            return ApiResponse::error(outputs.error());
        }
        json out = json::array();
        for (const auto& o : *outputs) {
            const auto format = load_format(paths, o.format);
            json item = {{"id", o.id},
                         {"format", o.format},
                         {"label", output_label(paths, o)},
                         {"aspect", format ? format->aspect : "16:9"},
                         {"main", o.main}};
            if (auto plan =
                    load_document<models::EditPlan>(paths.project_file(p.at("id"), models::edit_plan_file(o.id)))) {
                item["plan"] = {{"duration_s", plan_duration(*plan)}, {"sections", plan->sections.size()}};
                if (plan->title) {
                    item["title"] = *plan->title;
                }
            }
            json renders = json::array();
            for (const bool preview : {false, true}) {
                if (auto info = load_document<models::RenderInfo>(
                        paths.project_file(p.at("id"), models::render_info_file(o.id, preview)))) {
                    renders.push_back({{"preview", preview},
                                       {"output", info->output},
                                       {"url", "/media/" + p.at("id") + "/" + info->output},
                                       {"duration_s", info->duration_s},
                                       {"rendered_at", info->rendered_at}});
                }
            }
            item["renders"] = renders;
            out.push_back(item);
        }
        return ApiResponse::json(kOk, out);
    });

    add("GET", "/api/projects/{id}/costs", [&paths](const ApiRequest&, const Params& p) {
        auto costs = load_costs(paths, p.at("id"));
        if (!costs) {
            return ApiResponse::error(costs.error());
        }
        const auto s = summarize_costs(*costs);
        json totals = json::array();
        for (const auto& c : s.per_category) {
            totals.push_back({{"category", c.category}, {"label", c.label}, {"amount", c.amount}});
        }
        json summary = {{"per_category", totals}, {"total", s.total}, {"total_text", rupiah(s.total)}};
        if (s.per_person) {
            summary["per_person"] = *s.per_person;
        }
        return ApiResponse::json(kOk, {{"costs", *costs}, {"summary", summary}});
    });
    add("PUT", "/api/projects/{id}/costs", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        return from(save_costs(paths, p.at("id"), *body));
    });
    add("GET", "/api/projects/{id}/kids-rating",
        [&paths](const ApiRequest&, const Params& p) { return from(load_kids_rating(paths, p.at("id"))); });
    add("PUT", "/api/projects/{id}/kids-rating", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        return from(save_kids_rating(paths, p.at("id"), *body));
    });
    add("GET", "/api/locations", [&paths](const ApiRequest&, const Params&) { return from(load_locations(paths)); });
    add("PUT", "/api/locations", [&paths](const ApiRequest& r, const Params&) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        return from(save_locations(paths, *body));
    });
    add("GET", "/api/sun", [](const ApiRequest& r, const Params&) {
        SunQuery q;
        const auto number = [&](const std::string& key, double fallback) -> std::optional<double> {
            const auto text = query_value(r, key);
            if (text.empty()) {
                return fallback;
            }
            double v = 0.0;
            const std::string_view view(text);
            const auto [end, ec] = std::from_chars(view.data(), std::to_address(view.end()), v);
            if (ec != std::errc() || end != std::to_address(view.end())) {
                return std::nullopt;
            }
            return v;
        };
        const auto lat = number("lat", std::nan(""));
        const auto lon = number("lon", std::nan(""));
        const auto tz = number("tz", kDefaultUtcOffsetH);
        if (!lat || !lon || !tz || std::isnan(*lat) || std::isnan(*lon)) {
            return ApiResponse::error(
                Error{ErrorCode::InvalidArgument, "Isi lat dan lon dengan angka, misalnya lat=-8.02&lon=110.32.", {}});
        }
        q.latitude = *lat;
        q.longitude = *lon;
        q.utc_offset_h = *tz;
        const auto date = query_value(r, "date");
        if (auto set = set_query_date(q, date.empty() ? today_utc() : date); !set) {
            return ApiResponse::error(set.error());
        }
        auto t = sun_times(q);
        if (!t) {
            return ApiResponse::error(t.error());
        }
        const auto clock = [](const std::optional<double>& m) -> json {
            return m ? json(clock_text(*m)) : json(nullptr);
        };
        return ApiResponse::json(kOk, {{"date", std::format("{:04}-{:02}-{:02}", q.year, q.month, q.day)},
                                       {"utc_offset_h", q.utc_offset_h},
                                       {"sunrise", clock(t->sunrise_min)},
                                       {"sunset", clock(t->sunset_min)},
                                       {"solar_noon", clock_text(t->solar_noon_min)},
                                       {"golden_morning", window_json(t->golden_morning)},
                                       {"golden_evening", window_json(t->golden_evening)},
                                       {"blue_morning", window_json(t->blue_morning)},
                                       {"blue_evening", window_json(t->blue_evening)}});
    });
}

// Shot list and footage evaluation (Fase 8).
void Api::register_shot_routes() {
    const Paths& paths = deps_.paths;
    JobManager& jobs = deps_.jobs;

    // ---- shot list (Saran pengambilan footage)
    add("GET", "/api/shot-templates", [&paths](const ApiRequest&, const Params&) {
        json out = json::array();
        for (const auto& id : shot_template_ids(paths)) {
            auto tpl = load_shot_template(paths, id);
            if (!tpl) {
                continue;  // a broken user template must not hide the others
            }
            json subtypes = json::array();
            for (const auto& [sid, sub] : tpl->subtypes) {
                subtypes.push_back({{"id", sid}, {"name", sub.name}});
            }
            out.push_back({{"id", tpl->id}, {"theme", tpl->theme}, {"name", tpl->name}, {"subtypes", subtypes}});
        }
        return ApiResponse::json(kOk, {{"templates", out}});
    });
    add("GET", "/api/projects/{id}/brief", [&paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        return from(load_brief(paths, p.at("id")));
    });
    add("POST", "/api/projects/{id}/brief", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        auto project = load_project(paths, p.at("id"));
        if (!project) {
            return ApiResponse::error(project.error());
        }
        json doc = *body;
        doc["schema_version"] = models::DocumentTraits<models::Brief>::version;
        if (doc.is_object() && !doc.contains("trip_type")) {
            doc["trip_type"] = project->trip_type;  // chosen when the project was made
        }
        if (auto valid = SchemaRegistry::builtin().validate("brief", doc, "brief"); !valid) {
            return ApiResponse::error(valid.error());
        }
        return from(save_brief(paths, p.at("id"), doc.get<models::Brief>()));
    });
    add("GET", "/api/projects/{id}/shotlist", [&paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto list = load_shot_list(paths, p.at("id"));
        if (!list) {
            return ApiResponse::error(list.error());
        }
        auto brief = load_brief(paths, p.at("id"));
        const bool outdated = brief && list->brief_hash && *list->brief_hash != brief_hash(*brief);
        return ApiResponse::json(kOk, {{"shotlist", *list}, {"brief_changed", outdated}});
    });
    add("PUT", "/api/projects/{id}/shotlist", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        json doc = *body;
        if (!doc.contains("schema_version")) {
            doc["schema_version"] = models::DocumentTraits<models::ShotList>::version;
        }
        if (auto valid = SchemaRegistry::builtin().validate("shotlist", doc, "shot list"); !valid) {
            return ApiResponse::error(valid.error());
        }
        auto list = doc.get<models::ShotList>();
        const int revision = list.revision;
        return from(save_edited_shot_list(paths, p.at("id"), std::move(list), revision));
    });
    add("POST", "/api/projects/{id}/shotlist/generate", [&paths, &jobs](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        if (auto brief = load_brief(paths, p.at("id")); !brief) {
            return ApiResponse::error(brief.error());
        }
        models::Job job;
        job.project = p.at("id");
        job.stage = std::string(kShotListJob);
        job.no_ai = truthy(*body, "no_ai");
        return accepted(jobs.submit(job));
    });
    add("PATCH", "/api/projects/{id}/shotlist/items/{item}", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        auto change = shot_change_from_json(*body, p.at("item"), now_iso8601_utc());
        if (!change) {
            return ApiResponse::error(change.error());
        }
        auto synced = sync_offline_changes(paths, p.at("id"), std::vector<ShotChange>{*change});
        if (!synced) {
            return ApiResponse::error(synced.error());
        }
        if (!synced->result.conflicts.empty()) {
            return ApiResponse::error(Error{ErrorCode::Conflict, synced->result.conflicts.front().reason, {}});
        }
        return ApiResponse::json(kOk, synced->list);
    });
    add("POST", "/api/projects/{id}/shotlist/sync", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        const auto it = body->find("changes");
        if (it == body->end() || !it->is_array()) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument, R"(Kirim daftar perubahan di "changes".)", {}});
        }
        std::vector<ShotChange> changes;
        for (const auto& c : *it) {
            auto change = shot_change_from_json(c, c.is_object() ? c.value("item_id", "") : "", now_iso8601_utc());
            if (!change) {
                return ApiResponse::error(change.error());
            }
            changes.push_back(std::move(*change));
        }
        auto synced = sync_offline_changes(paths, p.at("id"), changes);
        if (!synced) {
            return ApiResponse::error(synced.error());
        }
        json conflicts = json::array();
        for (const auto& c : synced->result.conflicts) {
            conflicts.push_back({{"item_id", c.item_id}, {"reason", c.reason}});
        }
        return ApiResponse::json(
            kOk, {{"shotlist", synced->list}, {"applied", synced->result.applied}, {"conflicts", conflicts}});
    });
    add("GET", "/api/projects/{id}/shotlist/export", [&paths](const ApiRequest&, const Params& p) {
        auto list = load_shot_list(paths, p.at("id"));
        if (!list) {
            return ApiResponse::error(list.error());
        }
        auto brief = load_brief(paths, p.at("id"));
        if (!brief) {
            return ApiResponse::error(brief.error());
        }
        ApiResponse out;
        out.body = shot_list_markdown(*list, *brief);
        out.content_type = "text/markdown; charset=utf-8";
        return out;
    });
    add("GET", "/api/projects/{id}/gap-report", [&paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto report = load_document<models::GapReport>(paths.project_file(p.at("id"), "gap_report.json"));
        if (!report) {
            return report.error().code == ErrorCode::NotFound
                       ? not_found(
                             "Footage belum dievaluasi. Salin footage hari ini, jalankan analisis, lalu tekan "
                             "Evaluasi.")
                       : ApiResponse::error(report.error());
        }
        auto markdown = read_text_file(paths.project_file(p.at("id"), std::string(kGapReportMd)));
        return ApiResponse::json(kOk, {{"report", *report}, {"markdown", markdown.value_or("")}});
    });
    add("POST", "/api/projects/{id}/gap-report", [&paths, &jobs](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        if (auto list = load_shot_list(paths, p.at("id")); !list) {
            return ApiResponse::error(list.error());
        }
        models::Job job;
        job.project = p.at("id");
        job.stage = std::string(kGapJob);
        job.no_ai = truthy(*body, "no_ai");
        return accepted(jobs.submit(job));
    });
}

void Api::register_routes() {
    const Paths& paths = deps_.paths;
    JobManager& jobs = deps_.jobs;

    // ---- server
    add("GET", "/api/health", [](const ApiRequest&, const Params&) {
        return ApiResponse::json(kOk, {{"status", "ok"}, {"version", kVersion}});
    });
    add("GET", "/api/server", [this](const ApiRequest&, const Params&) {
        const auto info = deps_.server_info ? deps_.server_info() : ServerInfo{};
        json out = {{"version", kVersion}, {"lan", info.lan},   {"https", info.https},
                    {"port", info.port},   {"urls", info.urls}, {"data_dir", deps_.paths.root().string()}};
        if (info.lan && !info.urls.empty()) {
            const auto ca_url = info.urls.front() + "/ca.crt";
            const auto open_url = info.urls.front() + "/?token=" + info.token;
            out["ca"] = {{"download_url", ca_url},
                         {"fingerprint", info.ca_fingerprint},
                         {"qr_svg", qr_svg(ca_url).value_or("")}};
            out["open_url"] = open_url;
            out["open_qr_svg"] = qr_svg(open_url).value_or("");
        }
        return ApiResponse::json(kOk, out);
    });

    // ---- projects
    add("GET", "/api/projects", [&paths, &jobs](const ApiRequest&, const Params&) {
        json list = json::array();
        for (const auto& p : list_projects(paths)) {
            json item = p;
            if (auto active = jobs.active_for(p.id)) {
                item["active_job"] = *active;
            }
            list.push_back(std::move(item));
        }
        return ApiResponse::json(kOk, {{"projects", list}});
    });
    add("POST", "/api/projects", [&paths](const ApiRequest& r, const Params&) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        NewProjectOptions options;
        options.id = body->value("id", "");
        if (auto name = optional_string(*body, "name")) {
            options.name = *name;
        }
        for (const auto& dir : body->value("inputs", json::array())) {
            if (dir.is_string()) {
                options.input_dirs.emplace_back(dir.get<std::string>());
            }
        }
        if (options.input_dirs.empty()) {
            return ApiResponse::error(
                Error{ErrorCode::InvalidArgument, "Pilih minimal satu folder footage untuk proyek ini.", {}});
        }
        options.format = body->value("format", std::string("panduan_keluarga"));
        const auto theme = parse_theme(body->value("theme", std::string("lainnya")));
        if (!theme) {
            return ApiResponse::error(
                Error{ErrorCode::InvalidArgument, "Tema tidak dikenal. Pilih pantai, pegunungan, atau lainnya.", {}});
        }
        options.theme = *theme;
        options.trip_type = truthy(*body, "casual") ? models::TripType::Casual : models::TripType::FullShoot;
        return from(create_project(paths, options), kCreated);
    });
    add("GET", "/api/projects/{id}", [this, &paths, &jobs](const ApiRequest& r, const Params& p) {
        auto project = load_project(paths, p.at("id"));
        if (!project) {
            return ApiResponse::error(project.error());
        }
        json out = {{"project", *project}};
        if (auto config = deps_.load_config(); config && deps_.stage_states) {
            RenderOptions render;
            render.preview = query_value(r, "preview") == "true";
            json stages = json::array();
            for (const auto& s : deps_.stage_states(*config, project->id, render)) {
                stages.push_back({{"name", s.name}, {"done", s.done}});
            }
            out["stages"] = stages;
        }
        if (auto active = jobs.active_for(project->id)) {
            out["active_job"] = *active;
        }
        json renders = json::array();
        for (const bool preview : {false, true}) {
            if (auto info = load_document<models::RenderInfo>(
                    paths.project_file(project->id, models::render_info_file(project->format, preview)))) {
                renders.push_back({{"preview", preview},
                                   {"output", info->output},
                                   {"url", "/media/" + project->id + "/" + info->output},
                                   {"duration_s", info->duration_s},
                                   {"rendered_at", info->rendered_at}});
            }
        }
        out["renders"] = renders;
        json shots = {{"has_brief", fs::exists(paths.project_file(project->id, "brief.json"))},
                      {"has_shotlist", fs::exists(paths.project_file(project->id, "shotlist.json"))}};
        if (auto report = load_document<models::GapReport>(paths.project_file(project->id, "gap_report.json"))) {
            shots["gap_report_at"] = report->created_at;
        }
        out["shots"] = shots;
        return ApiResponse::json(kOk, out);
    });
    add("GET", "/api/projects/{id}/log", [&paths](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        constexpr std::size_t kDefaultLines = 200;
        constexpr std::size_t kMaxLines = 2000;
        std::size_t wanted = kDefaultLines;
        if (const auto text = query_value(r, "lines"); !text.empty()) {
            std::size_t n = 0;
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);  // NOLINT
            if (ec != std::errc{} || end != text.data() + text.size() || n == 0) {              // NOLINT
                return ApiResponse::error(Error{ErrorCode::InvalidArgument, "lines harus angka 1 sampai 2000.", {}});
            }
            wanted = std::min(n, kMaxLines);
        }
        const auto file = paths.project_logs_dir(p.at("id")) / "travelcut.log";
        std::vector<std::string> lines;
        if (auto text = read_text_file(file)) {
            std::size_t start = 0;
            while (start < text->size()) {
                auto end = text->find('\n', start);
                if (end == std::string::npos) {
                    end = text->size();
                }
                lines.emplace_back(text->substr(start, end - start));
                start = end + 1;
            }
        }
        if (lines.size() > wanted) {
            lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(wanted));
        }
        return ApiResponse::json(kOk, {{"lines", lines}});
    });
    add("DELETE", "/api/projects/{id}", [&paths, &jobs](const ApiRequest&, const Params& p) {
        if (auto active = jobs.active_for(p.at("id"))) {
            return ApiResponse::error(Error{ErrorCode::Conflict,
                                            "Proyek ini sedang diproses. Batalkan pekerjaannya dulu sebelum menghapus.",
                                            active->id});
        }
        auto entry = trash_project(paths, p.at("id"));
        if (!entry) {
            return ApiResponse::error(entry.error());
        }
        return ApiResponse::json(
            kOk, {{"trash_entry", entry->entry},
                  {"deleted_at", entry->deleted_at},
                  {"message",
                   "Proyek dipindah ke tempat sampah. Footage asli tidak disentuh. Bisa dipulihkan dari "
                   "tempat sampah."}});
    });
    add("PATCH", "/api/projects/{id}/status", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        auto status = parse_project_status(body->value("status", ""));
        if (!status) {
            return ApiResponse::error(status.error());
        }
        return from(change_project_status(paths, p.at("id"), *status, optional_string(*body, "upload_date")));
    });
    add("GET", "/api/trash", [&paths](const ApiRequest&, const Params&) {
        json list = json::array();
        for (const auto& e : list_trash(paths)) {
            list.push_back({{"entry", e.entry}, {"project", e.project}, {"deleted_at", e.deleted_at}});
        }
        return ApiResponse::json(kOk, {{"entries", list}});
    });
    add("POST", "/api/trash/{entry}/restore",
        [&paths](const ApiRequest&, const Params& p) { return from(restore_project(paths, p.at("entry"))); });

    // ---- project data
    add("GET", "/api/projects/{id}/clips", [&paths](const ApiRequest&, const Params& p) {
        return document<models::ClipList>(paths.project_file(p.at("id"), "clips.json"),
                                          "Klip belum dibaca. Jalankan tahap ingest dulu.");
    });
    add("GET", "/api/projects/{id}/scenes", [&paths](const ApiRequest&, const Params& p) {
        return document<models::SceneList>(paths.project_file(p.at("id"), "scenes.json"),
                                           "Scene belum ada. Jalankan tahap analyze dulu.");
    });
    add("GET", "/api/projects/{id}/transcript", [&paths](const ApiRequest&, const Params& p) {
        return document<models::Transcript>(paths.project_file(p.at("id"), "transcript.json"),
                                            "Transkrip belum ada. Jalankan tahap transcribe dulu.");
    });

    // ---- edit plan
    add("GET", "/api/projects/{id}/plan", [&paths](const ApiRequest& r, const Params& p) {
        auto inputs = load_plan_inputs(paths, p.at("id"), query_value(r, "format"));
        if (!inputs) {
            return ApiResponse::error(inputs.error());
        }
        if (!fs::exists(inputs->plan_file(paths))) {
            return not_found("Rencana edit belum ada. Jalankan tahap plan dulu.");
        }
        auto check = check_plan_file(paths, *inputs);
        if (!check) {
            return ApiResponse::error(check.error());
        }
        return ApiResponse::json(
            kOk, {{"format", inputs->output}, {"plan", check->plan}, {"issues", issues_json(check->issues)}});
    });
    add("PUT", "/api/projects/{id}/plan", [&paths](const ApiRequest& r, const Params& p) {
        auto inputs = load_plan_inputs(paths, p.at("id"), query_value(r, "format"));
        if (!inputs) {
            return ApiResponse::error(inputs.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        json doc = body->contains("plan") ? body->at("plan") : *body;
        if (!doc.contains("schema_version")) {
            doc["schema_version"] = models::DocumentTraits<models::EditPlan>::version;
        }
        if (auto valid = SchemaRegistry::builtin().validate("edit_plan", doc, "rencana edit"); !valid) {
            return ApiResponse::error(valid.error());
        }
        const auto plan = doc.get<models::EditPlan>();
        if (plan.format != inputs->output) {
            return ApiResponse::error(
                Error{ErrorCode::InvalidArgument,
                      std::format("Rencana ini untuk format {}, bukan {}.", plan.format, inputs->output),
                      {}});
        }
        const double target = plan.target_duration_s > 0.0 ? plan.target_duration_s : inputs->target_s();
        const auto issues = validate_plan(plan, inputs->context(target));
        if (has_errors(issues)) {
            auto response = ApiResponse::json(
                http_status(ErrorCode::Validation),
                {{"error",
                  {{"code", "validation"},
                   {"message",
                    "Rencana edit belum valid; perbaiki dulu bagian yang ditandai. Rencana lama tetap "
                    "tersimpan."},
                   {"detail", describe_issues(issues)}}},
                 {"issues", issues_json(issues)}});
            return response;
        }
        const auto file = inputs->plan_file(paths);
        archive_plan(file, plan_history_dir(paths, p.at("id"), inputs->output));
        if (auto saved = save_document(file, plan); !saved) {
            return ApiResponse::error(saved.error());
        }
        return ApiResponse::json(kOk, {{"format", inputs->output}, {"plan", plan}, {"issues", issues_json(issues)}});
    });
    add("GET", "/api/projects/{id}/plan/history", [&paths](const ApiRequest& r, const Params& p) {
        auto inputs = load_plan_inputs(paths, p.at("id"), query_value(r, "format"));
        if (!inputs) {
            return ApiResponse::error(inputs.error());
        }
        json versions = json::array();
        std::error_code ec;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(plan_history_dir(paths, p.at("id"), inputs->output), ec)) {
            if (e.path().extension() == ".json") {
                files.push_back(e.path());
            }
        }
        std::ranges::sort(files, std::ranges::greater{});
        for (const auto& f : files) {
            json v = {{"version", f.stem().string()}};
            if (auto plan = load_document<models::EditPlan>(f)) {
                v["duration_s"] = plan_duration(*plan);
                v["sections"] = plan->sections.size();
            }
            versions.push_back(std::move(v));
        }
        const auto ai = inputs->plan_file(paths, true);
        return ApiResponse::json(kOk,
                                 {{"format", inputs->output}, {"versions", versions}, {"has_ai_plan", fs::exists(ai)}});
    });
    add("GET", "/api/projects/{id}/plan/history/{version}", [&paths](const ApiRequest& r, const Params& p) {
        auto inputs = load_plan_inputs(paths, p.at("id"), query_value(r, "format"));
        if (!inputs) {
            return ApiResponse::error(inputs.error());
        }
        const auto& version = p.at("version");
        const bool safe = !version.empty() && std::ranges::all_of(version, [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-';
        });
        if (!safe) {
            return not_found("Versi " + version + " tidak ada.");
        }
        const fs::path file = version == "ai"
                                  ? inputs->plan_file(paths, true)
                                  : plan_history_dir(paths, p.at("id"), inputs->output) / (version + ".json");
        return document<models::EditPlan>(file, "Versi " + version + " tidak ada.");
    });

    // ---- jobs
    add("POST", "/api/projects/{id}/stages/{stage}/run", [&paths, &jobs](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        const auto& stage = p.at("stage");
        if (!is_job_stage(stage) || stage == kBackupJob || stage == kShotListJob || stage == kGapJob) {
            std::string names;
            for (const auto& n : pipeline_stage_names()) {
                names += n + ", ";
            }
            return ApiResponse::error(Error{ErrorCode::InvalidArgument,
                                            std::format("Tahap \"{}\" tidak dikenal. Pilihan: {}semua.", stage, names),
                                            {}});
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        models::Job job;
        job.project = p.at("id");
        job.stage = stage;
        job.rerun = truthy(*body, "rerun");
        job.preview = truthy(*body, "preview");
        job.format = optional_string(*body, "format");
        return accepted(jobs.submit(job));
    });
    add("GET", "/api/jobs", [&jobs](const ApiRequest& r, const Params&) {
        const auto project = query_value(r, "project");
        return ApiResponse::json(
            kOk, {{"jobs", jobs.list(project.empty() ? std::nullopt : std::optional<std::string>(project))}});
    });
    add("GET", "/api/jobs/{job}", [&jobs](const ApiRequest&, const Params& p) {
        auto job = jobs.find(p.at("job"));
        return job ? ApiResponse::json(kOk, *job) : not_found("Pekerjaan " + p.at("job") + " tidak ditemukan.");
    });
    add("POST", "/api/jobs/{job}/cancel",
        [&jobs](const ApiRequest&, const Params& p) { return from(jobs.cancel(p.at("job"))); });

    register_shot_routes();
    register_format_routes();
    register_calendar_routes();
    register_music_routes();
    register_studio_routes();

    // ---- metadata
    add("GET", "/api/projects/{id}/metadata", [&paths](const ApiRequest&, const Params& p) {
        return document<models::YoutubeMetadata>(paths.project_file(p.at("id"), "youtube.json"),
                                                 "Metadata belum ada. Jalankan tahap metadata dulu.");
    });
    add("PUT", "/api/projects/{id}/metadata", [&paths](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        json doc = *body;
        if (!doc.contains("schema_version")) {
            doc["schema_version"] = models::DocumentTraits<models::YoutubeMetadata>::version;
        }
        if (auto valid = SchemaRegistry::builtin().validate("youtube", doc, "metadata"); !valid) {
            return ApiResponse::error(valid.error());
        }
        const auto meta = doc.get<models::YoutubeMetadata>();
        if (auto saved = save_document(paths.project_file(p.at("id"), "youtube.json"), meta); !saved) {
            return ApiResponse::error(saved.error());
        }
        if (auto saved = write_text_file_atomic(paths.project_file(p.at("id"), "youtube.txt"), youtube_text_file(meta));
            !saved) {
            return ApiResponse::error(saved.error());
        }
        return ApiResponse::json(kOk, meta);
    });

    // ---- quality check
    add("GET", "/api/projects/{id}/quality-report", [&paths](const ApiRequest&, const Params& p) {
        auto project = load_project(paths, p.at("id"));
        if (!project) {
            return ApiResponse::error(project.error());
        }
        auto report = load_document<models::QualityReport>(paths.project_file(p.at("id"), "quality_report.json"));
        if (!report) {
            return report.error().code == ErrorCode::NotFound
                       ? not_found("Belum ada laporan pemeriksa kualitas. Jalankan pemeriksaan dulu.")
                       : ApiResponse::error(report.error());
        }
        const auto c = count_findings(report->findings);
        return ApiResponse::json(
            kOk, {{"report", *report},
                  {"current", quality_report_current(paths, p.at("id"), report->format, report->preview)},
                  {"counts", {{"hijau", c.green}, {"kuning", c.yellow}, {"merah", c.red}}}});
    });
    add("POST", "/api/projects/{id}/quality-report", [&paths, &jobs](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        models::Job job;
        job.project = p.at("id");
        job.stage = "check";
        job.preview = truthy(*body, "preview");
        job.format = optional_string(*body, "format");
        return accepted(jobs.submit(job));
    });

    // ---- backup & diagnosis
    add("GET", "/api/projects/{id}/backup", [&paths](const ApiRequest&, const Params& p) {
        auto project = load_project(paths, p.at("id"));
        if (!project) {
            return ApiResponse::error(project.error());
        }
        models::BackupStatus status;
        if (auto loaded = load_document<models::BackupStatus>(paths.project_file(p.at("id"), "backup.json"))) {
            status = std::move(*loaded);
        }
        auto sources = backup_sources(*project);
        if (!sources) {
            return ApiResponse::error(sources.error());
        }
        std::uint64_t total = 0;
        for (const auto& s : *sources) {
            total += s.size_bytes;
        }
        json copies = json::array();
        for (const auto& c : status.copies) {
            std::error_code ec;
            copies.push_back({{"target_dir", c.target_dir},
                              {"files", c.files.size()},
                              {"created_at", c.created_at},
                              {"verified_at", c.verified_at.value_or("")},
                              {"reachable", fs::is_directory(c.target_dir, ec)}});
        }
        return ApiResponse::json(kOk, {{"files", sources->size()},
                                       {"total_bytes", total},
                                       {"copies", copies},
                                       {"warnings", backup_warnings(status, *sources)}});
    });
    add("POST", "/api/projects/{id}/backup", [&paths, &jobs](const ApiRequest& r, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        models::Job job;
        job.project = p.at("id");
        job.stage = std::string(kBackupJob);
        job.target = optional_string(*body, "to");
        job.verify = truthy(*body, "verify");
        if (!job.target && !job.verify) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument,
                                            R"(Isi folder tujuan ("to") atau minta pemeriksaan ("verify": true).)",
                                            {}});
        }
        if (job.target && !fs::path(*job.target).is_absolute()) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument,
                                            "Folder tujuan backup harus berupa path lengkap, misalnya /media/disk.",
                                            {}});
        }
        return accepted(jobs.submit(job));
    });
    add("POST", "/api/projects/{id}/diagnose", [this, &paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        const auto report = deps_.doctor ? deps_.doctor(*config) : DoctorReport{};
        const auto rules = RedactionRules::for_paths(paths, deps_.home);
        const auto out = paths.project_dir(p.at("id")) / "tmp" / "diagnosis.zip";
        std::error_code ec;
        fs::create_directories(out.parent_path(), ec);
        auto bundle = create_diagnostic_bundle(paths, p.at("id"), report, rules, out);
        if (!bundle) {
            return ApiResponse::error(bundle.error());
        }
        std::ifstream in(out, std::ios::binary);
        std::ostringstream bytes;
        bytes << in.rdbuf();
        in.close();
        fs::remove(out, ec);
        ApiResponse response;
        response.body = bytes.str();
        response.content_type = "application/zip";
        response.headers["Content-Disposition"] =
            std::format(R"(attachment; filename="diagnosis-travelcut-{}-{}.zip")", p.at("id"), today_utc());
        return response;
    });

    // ---- settings, music, files, doctor
    add("GET", "/api/settings", [&paths](const ApiRequest&, const Params&) {
        auto config = load_settings_json(paths.config_file(), "config", "config.yaml", kConfigVersion);
        if (!config) {
            return ApiResponse::error(config.error());
        }
        auto style = load_settings_json(paths.style_file(), "style", "style.yaml", kStyleVersion);
        if (!style) {
            return ApiResponse::error(style.error());
        }
        return ApiResponse::json(kOk, {{"config", *config}, {"style", *style}});
    });
    add("PUT", "/api/settings", [&paths](const ApiRequest& r, const Params&) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        bool restart = false;
        json out = json::object();
        for (const auto& [key, file, kind, version] :
             {std::tuple{"config", paths.config_file(), "config", kConfigVersion},
              std::tuple{"style", paths.style_file(), "style", kStyleVersion}}) {
            if (!body->contains(key)) {
                continue;
            }
            if (!body->at(key).is_object()) {
                return ApiResponse::error(
                    Error{ErrorCode::InvalidArgument, std::string(key) + " harus berupa objek.", {}});
            }
            auto current = load_settings_json(file, kind, std::string(kind) + ".yaml", version);
            if (!current) {
                return ApiResponse::error(current.error());
            }
            json merged = *current;
            deep_merge(merged, body->at(key));
            merged["schema_version"] = version;
            if (auto valid = SchemaRegistry::builtin().validate(kind, merged, std::string(kind) + ".yaml"); !valid) {
                return ApiResponse::error(valid.error());
            }
            if (std::string_view(key) == "style" && merged.contains("fonts")) {
                const auto brand = scan_brand(paths.brand_dir());
                const auto& fonts = merged.at("fonts");
                for (const auto& [field, role] : {std::pair{"title", "judul"}, std::pair{"body", "teks"}}) {
                    if (auto ok = check_style_font(brand, fonts.value(field, std::string()), role); !ok) {
                        return ApiResponse::error(ok.error());
                    }
                }
            }
            if (std::string_view(key) == "config" && merged.contains("llm")) {
                if (auto valid = validate_llm_config(merged.at("llm").get<LlmConfig>()); !valid) {
                    return ApiResponse::error(valid.error());
                }
            }
            if (std::string_view(key) == "config" &&
                merged.value("server", json::object()) != current->value("server", json::object())) {
                restart = true;
            }
            std::error_code ec;
            if (fs::exists(file, ec)) {
                fs::copy_file(file, fs::path(file.string() + ".bak"), fs::copy_options::overwrite_existing, ec);
            }
            const auto text = std::format(
                                  "# Disimpan dari halaman Pengaturan TravelCut ({}).\n# Versi sebelumnya: "
                                  "{}.bak\n",
                                  now_iso8601_utc(), file.filename().string()) +
                              json_to_yaml(merged);
            if (auto saved = write_text_file_atomic(file, text); !saved) {
                return ApiResponse::error(saved.error());
            }
            out[key] = merged;
        }
        out["restart_needed"] = restart;
        return ApiResponse::json(kOk, out);
    });
    add("GET", "/api/fs/browse", [this](const ApiRequest& r, const Params&) {
        auto requested = query_value(r, "path");
        fs::path dir = requested.empty() ? deps_.home : fs::path(requested);
        if (!dir.is_absolute()) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument, "Path harus lengkap (dimulai dari akar).", {}});
        }
        std::error_code ec;
        dir = fs::weakly_canonical(dir, ec);
        if (!fs::is_directory(dir, ec)) {
            return not_found("Folder " + dir.string() + " tidak ada.");
        }
        json dirs = json::array();
        std::size_t videos = 0;
        auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
        if (ec) {
            return ApiResponse::error(
                Error{ErrorCode::InvalidArgument, "Folder " + dir.string() + " tidak bisa dibuka.", ec.message()});
        }
        std::vector<std::string> names;
        for (const auto& e : it) {
            const auto name = e.path().filename().string();
            if (name.starts_with('.')) {
                continue;
            }
            if (e.is_directory(ec)) {
                names.push_back(name);
            } else if (is_video_file(e.path())) {
                ++videos;
            }
        }
        std::ranges::sort(names);
        for (const auto& n : names) {
            dirs.push_back({{"name", n}, {"path", (dir / n).string()}});
        }
        json out = {{"path", dir.string()}, {"dirs", dirs}, {"videos", videos}, {"home", deps_.home.string()}};
        if (dir.has_parent_path() && dir.parent_path() != dir) {
            out["parent"] = dir.parent_path().string();
        }
        return ApiResponse::json(kOk, out);
    });
    add("GET", "/api/sample-project", [this](const ApiRequest&, const Params&) {
        std::error_code ec;
        json out = {{"exists", fs::exists(deps_.paths.project_file(kSampleProjectId, "project.json"), ec)},
                    {"project_id", kSampleProjectId}};
        out["samples_dir"] = deps_.samples_dir ? json(deps_.samples_dir->string()) : json(nullptr);
        return ApiResponse::json(kOk, out);
    });
    add("POST", "/api/sample-project", [this](const ApiRequest& r, const Params&) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        const bool use_samples = truthy(*body, "use_samples");
        if (use_samples && !deps_.samples_dir) {
            return ApiResponse::error(Error{
                ErrorCode::NotFound, "Folder samples/ tidak ditemukan. Pakai proyek contoh dengan klip fiktif.", {}});
        }
        if (!deps_.create_sample) {
            return ApiResponse::error(Error{ErrorCode::Unsupported, "Proyek contoh tidak tersedia di sini.", {}});
        }
        return from(deps_.create_sample(use_samples), kCreated);
    });
    add("GET", "/api/system/doctor", [this](const ApiRequest&, const Params&) {
        auto config = deps_.load_config();
        if (!config) {
            return ApiResponse::error(config.error());
        }
        const auto report = deps_.doctor ? deps_.doctor(*config) : DoctorReport{};
        return ApiResponse::json(kOk, report.to_json());
    });

    // ---- paste mode (Fase 12 API)
    add("GET", "/api/projects/{id}/manual", [&paths](const ApiRequest&, const Params& p) {
        if (auto project = load_project(paths, p.at("id")); !project) {
            return ApiResponse::error(project.error());
        }
        json tasks = json::array();
        for (const auto& t : list_manual_tasks(paths, p.at("id"))) {
            tasks.push_back(to_json(t));
        }
        return ApiResponse::json(kOk, {{"tasks", tasks}});
    });
    add("GET", "/api/projects/{id}/manual/{task}/prompt", [&paths](const ApiRequest&, const Params& p) {
        auto text = manual_prompt(paths, p.at("id"), p.at("task"));
        if (!text) {
            return ApiResponse::error(text.error());
        }
        ApiResponse response;
        response.body = std::move(*text);
        response.content_type = "text/markdown; charset=utf-8";
        return response;
    });
    // Continues the job that waited for this answer, if any (not an error when none waits).
    const auto resume = [this](const std::string& project) -> json {
        auto job = deps_.jobs.resume_waiting(project);
        return job ? json(*job) : json(nullptr);
    };
    add("POST", "/api/projects/{id}/manual/{task}/answer", [&paths, resume](const ApiRequest& r, const Params& p) {
        std::string pasted = r.body;
        if (auto body = json::parse(r.body, nullptr, false);
            body.is_object() && body.contains("text") && body.at("text").is_string() && body.size() == 1) {
            pasted = body.at("text").get<std::string>();
        }
        auto answer = save_manual_answer(paths, p.at("id"), p.at("task"), pasted);
        if (!answer) {
            return ApiResponse::error(answer.error());
        }
        return ApiResponse::json(
            kOk, {{"task", p.at("task")}, {"status", "terjawab"}, {"answer", *answer}, {"job", resume(p.at("id"))}});
    });
    add("POST", "/api/projects/{id}/manual/{task}/skip", [&paths, resume](const ApiRequest&, const Params& p) {
        if (auto skipped = skip_manual_task(paths, p.at("id"), p.at("task")); !skipped) {
            return ApiResponse::error(skipped.error());
        }
        return ApiResponse::json(kOk, {{"task", p.at("task")}, {"status", "dilewati"}, {"job", resume(p.at("id"))}});
    });
    add("POST", "/api/projects/{id}/manual/{task}/reopen", [&paths](const ApiRequest&, const Params& p) {
        if (auto reopened = reopen_manual_task(paths, p.at("id"), p.at("task")); !reopened) {
            return ApiResponse::error(reopened.error());
        }
        return ApiResponse::json(kOk, {{"task", p.at("task")}, {"status", "menunggu"}});
    });

    // ---- AI quality (Fase 15 API)
    add("GET", "/api/eval/history",
        [&paths](const ApiRequest&, const Params&) { return from(load_eval_history(paths)); });
    add("GET", "/api/feedback", [&paths](const ApiRequest& r, const Params&) {
        const auto project = query_value(r, "project");
        if (auto valid = validate_project_id(project); !valid) {
            return ApiResponse::error(valid.error());
        }
        return from(load_feedback(paths, project));
    });
    add("POST", "/api/feedback", [&paths](const ApiRequest& r, const Params&) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        const auto project = body->value("project", "");
        if (auto valid = validate_project_id(project); !valid) {
            return ApiResponse::error(valid.error());
        }
        models::FeedbackEntry entry;
        entry.target = body->value("target", "");
        const auto rating = body->value("rating", "");
        if (rating != "suka" && rating != "tidak_suka") {
            return ApiResponse::error(
                Error{ErrorCode::InvalidArgument, R"(Nilai harus "suka" atau "tidak_suka".)", {}});
        }
        static const std::array kTargets = {"rencana_edit", "shot_list", "judul",
                                            "thumbnail",    "metadata",  "laporan_kekurangan"};
        if (std::ranges::find(kTargets, entry.target) == kTargets.end()) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument,
                                            "Target umpan balik harus salah satu dari: rencana_edit, shot_list, judul, "
                                            "thumbnail, metadata, laporan_kekurangan.",
                                            {}});
        }
        entry.rating = rating == "suka" ? models::FeedbackRating::Like : models::FeedbackRating::Dislike;
        entry.note = body->value("note", "");
        entry.format = optional_string(*body, "format");
        entry.prompt_version = optional_string(*body, "prompt_version");
        entry.model = optional_string(*body, "model");
        return from(add_feedback(paths, project, entry), kCreated);
    });
    add("GET", "/api/fewshot/{prompt}",
        [&paths](const ApiRequest&, const Params& p) { return from(load_fewshot(paths, p.at("prompt"))); });
    add("POST", "/api/fewshot/{prompt}", [&paths](const ApiRequest& r, const Params& p) {
        auto body = parse_body(r);
        if (!body) {
            return ApiResponse::error(body.error());
        }
        models::FewShotExample example;
        example.note = body->value("note", "");
        if (auto project = optional_string(*body, "project")) {
            if (auto valid = validate_project_id(*project); !valid) {
                return ApiResponse::error(valid.error());
            }
            example.project = *project;
        }
        example.output = body->value("output", json());
        return from(add_fewshot(paths, p.at("prompt"), example), kCreated);
    });
    add("DELETE", "/api/fewshot/{prompt}", [&paths](const ApiRequest& r, const Params& p) {
        const auto id = query_value(r, "id");
        if (id.empty()) {
            return ApiResponse::error(Error{ErrorCode::InvalidArgument, "Sebutkan contoh yang dihapus: ?id=...", {}});
        }
        if (auto removed = remove_fewshot(paths, p.at("prompt"), id); !removed) {
            return ApiResponse::error(removed.error());
        }
        return ApiResponse::json(kOk, {{"removed", id}});
    });
}

}  // namespace tc
