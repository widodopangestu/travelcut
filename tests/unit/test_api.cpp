#include <chrono>
#include <fstream>
#include <regex>
#include <set>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/Api.hpp"
#include "app/JobExecutor.hpp"
#include "app/SampleProject.hpp"
#include "app/ShotJobs.hpp"
#include "core/Document.hpp"
#include "core/QualityChecker.hpp"
#include "core/TimeUtil.hpp"
#include "stages/ShotStages.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

models::Segment seg(const std::string& id, const std::string& clip, double start, double end) {
    models::Segment s;
    s.id = id;
    s.clip_id = clip;
    s.start_s = start;
    s.end_s = end;
    s.reason = "momen bagus";
    return s;
}

models::PlanSection section(const std::string& id, std::vector<models::Segment> segments) {
    models::PlanSection s;
    s.id = id;
    s.title = "Bagian " + id;
    s.chapter_title = "Bab " + id;
    s.music_mood = "hangat_keluarga";
    s.segments = std::move(segments);
    return s;
}

struct ApiFixture : test::StageFixture {
    std::vector<models::Job> executed;
    std::mutex mutex;
    int waits{0};  // the first `waits` jobs stop for a Claude answer (paste mode)
    JobManager jobs{paths,
                    [this](const models::Job& j, const ProgressCallback&, const std::stop_token&) -> Result<void> {
                        const std::scoped_lock lock(mutex);
                        executed.push_back(j);
                        if (waits > 0) {
                            --waits;
                            return make_error(ErrorCode::AwaitingAnswer, "Menunggu jawaban Claude untuk tugas x.");
                        }
                        return {};
                    }};
    std::vector<MusicTask> music_tasks;
    MusicJobs music{[this](const MusicTask& t, const ProgressCallback&, const std::stop_token&) -> Result<std::string> {
        const std::scoped_lock lock(mutex);
        music_tasks.push_back(t);
        return std::string("selesai");
    }};
    bool config_ok{true};
    std::vector<bool> sample_calls;
    std::optional<fs::path> samples{};
    Api api{ApiDeps{paths, jobs,
                    [this]() -> Result<Config> {
                        if (!config_ok) {
                            return make_error(ErrorCode::Validation, "config.yaml tidak valid.");
                        }
                        return config;
                    },
                    [](const Config&) {
                        DoctorReport r;
                        r.checks.push_back({"ffmpeg", "FFmpeg", CheckLevel::Ok, "6.1", ""});
                        return r;
                    },
                    [](const Config&, const std::string&, const RenderOptions&) {
                        return std::vector<StageState>{{"ingest", true}, {"transcribe", false}};
                    },
                    [] {
                        ServerInfo info;
                        info.lan = true;
                        info.https = true;
                        info.port = 8443;
                        info.urls = {"https://192.168.1.20:8443"};
                        info.token = "abc";
                        info.ca_fingerprint = "AA:BB";
                        return info;
                    },
                    dir.path(),
                    [this](bool use_samples) -> Result<models::Project> {
                        sample_calls.push_back(use_samples);
                        models::Project p;
                        p.id = use_samples ? kSamplesProjectId : kSampleProjectId;
                        p.name = "Contoh";
                        p.created_at = "2026-07-12T08:00:00Z";
                        p.input_dirs = {"/contoh"};
                        return p;
                    },
                    std::nullopt, &music}};

    ApiFixture() {
        jobs.start();
        music.start();
        models::ClipList clips;
        for (const char* id : {"a", "b", "c"}) {
            models::Clip c;
            c.id = id;
            c.source_path = (footage / (std::string(id) + ".mp4")).string();
            c.duration_s = 40.0;
            c.device = "Kamera Contoh";
            clips.clips.push_back(c);
        }
        REQUIRE(save_document(project_dir() / "clips.json", clips));
    }

    ApiResponse call(const std::string& method, const std::string& path, const std::string& body = "",
                     std::map<std::string, std::string> query = {}) {
        return api.handle(ApiRequest{method, path, std::move(query), body});
    }

    static json body(const ApiResponse& r) { return json::parse(r.body); }

    // Three 40 s clips: target 72 s (hook ~4 s, spot ~48 s, penutup 20 s).
    static models::EditPlan valid_plan() {
        models::EditPlan plan;
        plan.format = "panduan_keluarga";
        plan.target_duration_s = 72.0;
        plan.sections = {section("hook", {seg("hook-1", "a", 0, 4)}),
                         section("spot", {seg("spot-1", "a", 4, 40), seg("spot-2", "b", 0, 12)}),
                         section("penutup", {seg("penutup-1", "c", 0, 20)})};
        return plan;
    }
};

}  // namespace

TEST_CASE("API routing, errors and server info", "[server][api]") {
    ApiFixture f;
    auto health = f.call("GET", "/api/health");
    CHECK(health.status == 200);
    CHECK(ApiFixture::body(health)["status"] == "ok");
    CHECK(health.content_type == "application/json; charset=utf-8");

    auto missing = f.call("GET", "/api/tidak-ada");
    CHECK(missing.status == 404);
    CHECK(ApiFixture::body(missing)["error"]["code"] == "not_found");
    CHECK(f.call("DELETE", "/api/health").status == 405);
    CHECK(f.call("GET", "/api/projects/..%2f/clips").status == 400);  // ids are folder names
    CHECK(f.call("GET", "/api/projects/../clips").status == 400);     // ".." is no project id

    auto info = ApiFixture::body(f.call("GET", "/api/server"));
    CHECK(info["lan"] == true);
    CHECK(info["ca"]["download_url"] == "https://192.168.1.20:8443/ca.crt");
    CHECK(info["ca"]["fingerprint"] == "AA:BB");
    CHECK(info["open_url"] == "https://192.168.1.20:8443/?token=abc");
    CHECK(info["ca"]["qr_svg"].get<std::string>().starts_with("<svg"));
    CHECK(info["open_qr_svg"].get<std::string>().starts_with("<svg"));

    CHECK(http_status(ErrorCode::Network) == 502);
    CHECK(http_status(ErrorCode::Timeout) == 504);
    CHECK(http_status(ErrorCode::Io) == 500);
    CHECK(http_status(ErrorCode::Cancelled) == 409);
    CHECK(http_status(ErrorCode::Unsupported) == 400);
    auto err = ApiResponse::error(Error{ErrorCode::Validation, "Pesan", "rincian"});
    CHECK(err.status == 422);
    CHECK(ApiFixture::body(err)["error"]["detail"] == "rincian");
}

TEST_CASE("API projects: create, list, read, status, delete and restore", "[server][api]") {
    ApiFixture f;
    auto created = f.call("POST", "/api/projects",
                          json{{"id", "gunung-2027"},
                               {"inputs", {f.footage.string()}},
                               {"theme", "pegunungan"},
                               {"name", "Gunung"},
                               {"casual", true}}
                              .dump());
    REQUIRE(created.status == 201);
    CHECK(ApiFixture::body(created)["theme"] == "pegunungan");
    CHECK(ApiFixture::body(created)["trip_type"] == "santai");
    CHECK(
        f.call("POST", "/api/projects", json{{"id", "gunung-2027"}, {"inputs", {f.footage.string()}}}.dump()).status ==
        400);  // exists
    CHECK(f.call("POST", "/api/projects", json{{"id", "x"}}.dump()).status == 400);
    CHECK(f.call("POST", "/api/projects", json{{"id", "x"}, {"inputs", {f.footage.string()}}, {"theme", "kota"}}.dump())
              .status == 400);
    CHECK(f.call("POST", "/api/projects", "{rusak").status == 400);

    auto list = ApiFixture::body(f.call("GET", "/api/projects"));
    REQUIRE(list["projects"].size() == 2);

    auto one = f.call("GET", "/api/projects/trip");
    REQUIRE(one.status == 200);
    auto detail = ApiFixture::body(one);
    CHECK(detail["project"]["id"] == "trip");
    CHECK(detail["stages"][0] == json{{"name", "ingest"}, {"done", true}});
    CHECK(detail["renders"].empty());
    CHECK(f.call("GET", "/api/projects/tidak-ada").status == 404);

    auto status = f.call("PATCH", "/api/projects/trip/status", json{{"status", "diedit"}}.dump());
    CHECK(status.status == 200);
    CHECK(ApiFixture::body(status)["status"] == "diedit");
    auto refused = f.call("PATCH", "/api/projects/trip/status", json{{"status", "siap_upload"}}.dump());
    CHECK(refused.status == 422);
    CHECK_THAT(ApiFixture::body(refused)["error"]["message"].get<std::string>(),
               ContainsSubstring("pemeriksa kualitas"));
    CHECK(f.call("PATCH", "/api/projects/trip/status", json{{"status", "x"}}.dump()).status == 400);
    CHECK(f.call("PATCH", "/api/projects/trip/status", "[").status == 400);

    auto deleted = f.call("DELETE", "/api/projects/gunung-2027");
    REQUIRE(deleted.status == 200);
    const auto entry = ApiFixture::body(deleted)["trash_entry"].get<std::string>();
    CHECK(fs::exists(f.footage));
    auto trash = ApiFixture::body(f.call("GET", "/api/trash"));
    REQUIRE(trash["entries"].size() == 1);
    CHECK(trash["entries"][0]["project"] == "gunung-2027");
    CHECK(f.call("POST", "/api/trash/" + entry + "/restore").status == 200);
    CHECK(fs::exists(f.paths.project_dir("gunung-2027") / "project.json"));
    CHECK(f.call("POST", "/api/trash/tidak-ada/restore").status == 404);
    CHECK(f.call("DELETE", "/api/projects/tidak-ada").status == 404);
}

TEST_CASE("API project data and the edit plan with history", "[server][api]") {
    ApiFixture f;
    CHECK(f.call("GET", "/api/projects/trip/clips").status == 200);
    auto scenes = f.call("GET", "/api/projects/trip/scenes");
    CHECK(scenes.status == 404);
    CHECK_THAT(ApiFixture::body(scenes)["error"]["message"].get<std::string>(), ContainsSubstring("analyze"));
    CHECK(f.call("GET", "/api/projects/trip/transcript").status == 404);
    CHECK(f.call("GET", "/api/projects/trip/plan").status == 404);

    auto plan = ApiFixture::valid_plan();
    auto put = f.call("PUT", "/api/projects/trip/plan", json(plan).dump());
    INFO(put.body);
    REQUIRE(put.status == 200);
    auto got = ApiFixture::body(f.call("GET", "/api/projects/trip/plan"));
    CHECK(got["format"] == "panduan_keluarga");
    CHECK(got["plan"]["sections"].size() == 3);
    CHECK(got["issues"].is_array());

    // Second save keeps the first in the history.
    plan.sections[1].title = "Pantai";
    REQUIRE(f.call("PUT", "/api/projects/trip/plan", json{{"plan", plan}}.dump()).status == 200);
    auto history = ApiFixture::body(f.call("GET", "/api/projects/trip/plan/history"));
    REQUIRE(history["versions"].size() == 1);
    CHECK(history["has_ai_plan"] == false);
    const auto version = history["versions"][0]["version"].get<std::string>();
    CHECK(history["versions"][0]["sections"] == 3);
    auto old = f.call("GET", "/api/projects/trip/plan/history/" + version);
    REQUIRE(old.status == 200);
    CHECK(ApiFixture::body(old)["sections"][1]["title"] == "Bagian spot");
    CHECK(f.call("GET", "/api/projects/trip/plan/history/tidak-ada").status == 404);
    CHECK(f.call("GET", "/api/projects/trip/plan/history/ai").status == 404);
    CHECK(f.call("GET", "/api/projects/trip/plan/history/..").status == 404);

    // Invalid plans are refused and the saved plan stays.
    auto broken = plan;
    broken.sections[1].segments[0].end_s = 90.0;  // beyond the 40 s clip
    auto invalid = f.call("PUT", "/api/projects/trip/plan", json(broken).dump());
    CHECK(invalid.status == 422);
    CHECK_FALSE(ApiFixture::body(invalid)["issues"].empty());
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/plan"))["plan"]["sections"][1]["title"] == "Pantai");
    CHECK(f.call("PUT", "/api/projects/trip/plan", json{{"format", "panduan_keluarga"}}.dump()).status == 422);
    auto other = plan;
    other.format = "shorts";
    CHECK(f.call("PUT", "/api/projects/trip/plan", json(other).dump()).status == 400);
    CHECK(f.call("PUT", "/api/projects/trip/plan", "x").status == 400);
    CHECK(f.call("GET", "/api/projects/trip/plan", "", {{"format", "tidak_ada"}}).status >= 400);
    CHECK(f.call("PUT", "/api/projects/trip/plan", "{}", {{"format", "tidak_ada"}}).status >= 400);
    CHECK(f.call("GET", "/api/projects/trip/plan/history", "", {{"format", "tidak_ada"}}).status >= 400);
    CHECK(f.call("GET", "/api/projects/trip/plan/history/x", "", {{"format", "tidak_ada"}}).status >= 400);
}

TEST_CASE("API jobs: run a stage, list and cancel", "[server][api]") {
    ApiFixture f;
    auto run = f.call("POST", "/api/projects/trip/stages/render/run", json{{"preview", true}, {"rerun", true}}.dump());
    REQUIRE(run.status == 202);
    const auto id = ApiFixture::body(run)["id"].get<std::string>();
    CHECK(ApiFixture::body(run)["job_id"] == id);
    REQUIRE(f.jobs.wait_idle(5s));
    {
        const std::scoped_lock lock(f.mutex);
        REQUIRE(f.executed.size() == 1);
        CHECK(f.executed[0].stage == "render");
        CHECK(f.executed[0].preview);
        CHECK(f.executed[0].rerun);
    }
    CHECK(f.call("POST", "/api/projects/trip/stages/semua/run").status == 202);
    REQUIRE(f.jobs.wait_idle(5s));
    auto bad = f.call("POST", "/api/projects/trip/stages/edit/run");
    CHECK(bad.status == 400);
    CHECK_THAT(ApiFixture::body(bad)["error"]["message"].get<std::string>(), ContainsSubstring("ingest"));
    CHECK(f.call("POST", "/api/projects/trip/stages/backup/run").status == 400);
    CHECK(f.call("POST", "/api/projects/tidak-ada/stages/ingest/run").status == 404);
    CHECK(f.call("POST", "/api/projects/trip/stages/ingest/run", "[").status == 400);

    auto list = ApiFixture::body(f.call("GET", "/api/jobs", "", {{"project", "trip"}}));
    CHECK(list["jobs"].size() == 2);
    CHECK(ApiFixture::body(f.call("GET", "/api/jobs"))["jobs"].size() == 2);
    CHECK(f.call("GET", "/api/jobs/" + id).status == 200);
    CHECK(f.call("GET", "/api/jobs/job-x").status == 404);
    CHECK(f.call("POST", "/api/jobs/" + id + "/cancel").status == 409);  // already finished
    CHECK(f.call("POST", "/api/jobs/job-x/cancel").status == 404);
}

TEST_CASE("API metadata, quality report and backup", "[server][api]") {
    ApiFixture f;
    CHECK(f.call("GET", "/api/projects/trip/metadata").status == 404);
    models::YoutubeMetadata meta;
    meta.format = "panduan_keluarga";
    meta.titles = {"Pantai Contoh bersama keluarga"};
    meta.description = "Liburan ke pantai.";
    meta.tags = {"pantai"};
    auto put = f.call("PUT", "/api/projects/trip/metadata", json(meta).dump());
    INFO(put.body);
    REQUIRE(put.status == 200);
    CHECK(fs::exists(f.project_dir() / "youtube.txt"));
    CHECK_THAT(test::read_file(f.project_dir() / "youtube.txt"), ContainsSubstring("Pantai Contoh bersama keluarga"));
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/metadata"))["titles"][0] ==
          "Pantai Contoh bersama keluarga");
    CHECK(f.call("PUT", "/api/projects/trip/metadata", json{{"titles", "bukan daftar"}}.dump()).status == 422);
    CHECK(f.call("PUT", "/api/projects/trip/metadata", "{").status == 400);
    CHECK(f.call("PUT", "/api/projects/tidak-ada/metadata", "{}").status == 404);

    CHECK(f.call("GET", "/api/projects/trip/quality-report").status == 404);
    models::QualityReport report;
    report.format = "panduan_keluarga";
    report.created_at = now_iso8601_utc();
    report.render_path = "output/trip.mp4";
    report.rendered_at = "2026-12-18T10:00:00Z";
    models::Finding red;
    red.rule = "audio.loudness";
    red.level = models::FindingLevel::Red;
    red.message = "Terlalu pelan";
    red.fix = "Naikkan volume";
    report.findings.push_back(red);
    REQUIRE(save_document(f.project_dir() / "quality_report.json", report));
    auto q = ApiFixture::body(f.call("GET", "/api/projects/trip/quality-report"));
    CHECK(q["counts"]["merah"] == 1);
    CHECK(q["current"] == false);  // no render
    auto check = f.call("POST", "/api/projects/trip/quality-report", json{{"preview", true}}.dump());
    REQUIRE(check.status == 202);
    CHECK(ApiFixture::body(check)["stage"] == "check");
    REQUIRE(f.jobs.wait_idle(5s));
    CHECK(f.call("POST", "/api/projects/tidak-ada/quality-report").status == 404);
    CHECK(f.call("POST", "/api/projects/trip/quality-report", "]").status == 400);
    CHECK(f.call("GET", "/api/projects/tidak-ada/quality-report").status == 404);

    test::write_file(f.footage / "a.mp4", "video");
    auto backup = ApiFixture::body(f.call("GET", "/api/projects/trip/backup"));
    CHECK(backup["files"] == 1);
    CHECK(backup["total_bytes"] == 5);
    CHECK_FALSE(backup["warnings"].empty());
    CHECK(f.call("POST", "/api/projects/trip/backup", "{}").status == 400);
    CHECK(f.call("POST", "/api/projects/trip/backup", json{{"to", "relatif"}}.dump()).status == 400);
    auto start = f.call("POST", "/api/projects/trip/backup", json{{"to", (f.dir.path() / "disk").string()}}.dump());
    REQUIRE(start.status == 202);
    CHECK(ApiFixture::body(start)["stage"] == "backup");
    CHECK(f.call("GET", "/api/projects/tidak-ada/backup").status == 404);
    CHECK(f.call("POST", "/api/projects/tidak-ada/backup", "{}").status == 404);
    CHECK(f.call("POST", "/api/projects/trip/backup", "x").status == 400);
}

TEST_CASE("the backup job copies with checksums and verifies", "[server][api]") {
    test::StageFixture f;
    test::write_file(f.footage / "a.mp4", "video-a");
    test::write_file(f.footage / "sub" / "b.mp4", "video-b");
    std::vector<StageProgress> progress;
    const auto on_progress = [&](const StageProgress& p) { progress.push_back(p); };
    auto copied = run_backup(f.paths, f.project, (f.dir.path() / "disk").string(), true, on_progress, {});
    REQUIRE(copied);
    CHECK_THAT(*copied, ContainsSubstring("2 file disalin"));
    CHECK_THAT(*copied, ContainsSubstring("1 salinan diperiksa"));
    CHECK_FALSE(progress.empty());
    test::write_file(f.dir.path() / "disk" / "trip" / "footage" / "a.mp4", "rusak!");
    auto verify = run_backup(f.paths, f.project, "", true, on_progress, {});
    REQUIRE_FALSE(verify);
    CHECK_THAT(verify.error().detail, ContainsSubstring("isinya berubah"));
    CHECK(run_backup(f.paths, "tidak-ada", "", true, {}, {}).error().code == ErrorCode::NotFound);

    // The executor refuses an empty backup request and reports a broken config.
    auto executor = make_job_executor(f.paths, [&]() -> Result<Config> { return f.config; });
    models::Job job;
    job.project = f.project;
    job.stage = "backup";
    CHECK(executor(job, {}, {}).error().code == ErrorCode::InvalidArgument);
    job.verify = true;
    CHECK_FALSE(executor(job, {}, {}));  // the copy is still broken
    auto broken = make_job_executor(
        f.paths, []() -> Result<Config> { return make_error(ErrorCode::Validation, "config.yaml rusak"); });
    CHECK(broken(job, {}, {}).error().message == "config.yaml rusak");
    CHECK(is_job_stage("semua"));
    CHECK(is_job_stage("render"));
    CHECK(is_job_stage("backup"));
    CHECK_FALSE(is_job_stage("edit"));
}

TEST_CASE("the job executor runs the check and pipeline stages", "[server][api]") {
    test::StageFixture f;
    auto executor = make_job_executor(f.paths, [&]() -> Result<Config> { return f.config; });
    models::Job job;
    job.project = f.project;
    job.stage = "check";
    auto check = executor(job, {}, {});
    REQUIRE_FALSE(check);
    CHECK_THAT(check.error().message, ContainsSubstring("belum ada"));
    job.stage = "ingest";
    job.rerun = true;
    auto ingest = executor(job, {}, {});  // empty footage folder: the stage explains what is missing
    REQUIRE_FALSE(ingest);
    CHECK_FALSE(ingest.error().message.empty());
    job.stage = "semua";
    CHECK_FALSE(executor(job, {}, {}));
    {
        auto lock = lock_project(f.paths, f.project);
        REQUIRE(lock);
        // Another program holds the project: server jobs wait (saying so) until cancelled.
        std::stop_source stop;
        std::vector<std::string> messages;
        const ProgressCallback progress = [&](const StageProgress& p) {
            messages.push_back(p.message);
            stop.request_stop();
        };
        job.stage = "check";
        CHECK(executor(job, progress, stop.get_token()).error().code == ErrorCode::Cancelled);
        job.stage = "ingest";
        CHECK(executor(job, progress, stop.get_token()).error().code == ErrorCode::Cancelled);
        REQUIRE(messages.size() == 2);
        CHECK(messages[0].find("Menunggu program TravelCut lain") != std::string::npos);
    }
}

TEST_CASE("API diagnosis, settings, music, files and doctor", "[server][api]") {
    ApiFixture f;
    auto zip = f.call("POST", "/api/projects/trip/diagnose");
    REQUIRE(zip.status == 200);
    CHECK(zip.content_type == "application/zip");
    CHECK(zip.body.starts_with("PK"));
    CHECK_THAT(zip.headers.at("Content-Disposition"), ContainsSubstring("diagnosis-travelcut-trip-"));
    CHECK_FALSE(fs::exists(f.project_dir() / "tmp" / "diagnosis.zip"));
    CHECK(f.call("POST", "/api/projects/tidak-ada/diagnose").status == 404);

    auto settings = ApiFixture::body(f.call("GET", "/api/settings"));
    CHECK(settings["config"]["server"]["port"] == 8080);
    CHECK(settings["style"].contains("channel_name"));
    auto changed = f.call("PUT", "/api/settings", json{{"config", {{"render", {{"transition_s", 0.8}}}}}}.dump());
    INFO(changed.body);
    REQUIRE(changed.status == 200);
    CHECK(ApiFixture::body(changed)["restart_needed"] == false);
    auto reloaded = load_config(f.paths.config_file());
    REQUIRE(reloaded);
    CHECK(reloaded->render.transition_s == 0.8);
    CHECK(reloaded->llm.premium_provider == "manual");  // everything else kept
    CHECK(fs::exists(fs::path(f.paths.config_file().string() + ".bak")));
    auto port =
        ApiFixture::body(f.call("PUT", "/api/settings", json{{"config", {{"server", {{"port", 9090}}}}}}.dump()));
    CHECK(port["restart_needed"] == true);
    CHECK(f.call("PUT", "/api/settings", json{{"config", {{"server", {{"port", "x"}}}}}}.dump()).status == 422);
    CHECK(load_config(f.paths.config_file())->server.port == 9090);  // the bad change was not written
    CHECK(f.call("PUT", "/api/settings", json{{"style", {{"channel_name", "Keluarga Contoh"}}}}.dump()).status == 200);
    CHECK(load_style(f.paths.style_file())->channel_name == "Keluarga Contoh");
    CHECK(f.call("PUT", "/api/settings", json{{"config", 5}}.dump()).status == 400);
    CHECK(f.call("PUT", "/api/settings", "x").status == 400);

    CHECK(ApiFixture::body(f.call("GET", "/api/music"))["tracks"].empty());

    fs::create_directories(f.dir.path() / "footage" / "hari-1");
    fs::create_directories(f.dir.path() / "footage" / ".cache");
    test::write_file(f.dir.path() / "footage" / "klip.MP4", "x");
    test::write_file(f.dir.path() / "footage" / "catatan.txt", "x");
    auto browse =
        ApiFixture::body(f.call("GET", "/api/fs/browse", "", {{"path", (f.dir.path() / "footage").string()}}));
    CHECK(browse["videos"] == 1);
    REQUIRE(browse["dirs"].size() == 1);
    CHECK(browse["dirs"][0]["name"] == "hari-1");
    CHECK(browse["parent"] == fs::weakly_canonical(f.dir.path()).string());
    CHECK(ApiFixture::body(f.call("GET", "/api/fs/browse"))["path"] == fs::weakly_canonical(f.dir.path()).string());
    CHECK(f.call("GET", "/api/fs/browse", "", {{"path", "relatif"}}).status == 400);
    CHECK(f.call("GET", "/api/fs/browse", "", {{"path", (f.dir.path() / "tidak-ada").string()}}).status == 404);

    auto doctor = ApiFixture::body(f.call("GET", "/api/system/doctor"));
    CHECK(doctor.dump().find("ffmpeg") != std::string::npos);
    f.config_ok = false;
    CHECK(f.call("GET", "/api/system/doctor").status == 422);
    CHECK(f.call("POST", "/api/projects/trip/diagnose").status == 422);
    CHECK(f.call("GET", "/api/projects/trip").status == 200);  // stages are optional
}

TEST_CASE("API paste mode and AI feedback", "[server][api]") {
    ApiFixture f;
    const auto dir = f.project_dir() / "manual";
    test::write_file(dir / "thumbnail_text.prompt.md", "# Teks thumbnail");
    test::write_file(dir / "thumbnail_text.schema.json", R"({"type":"object","required":["texts"]})");
    auto tasks = ApiFixture::body(f.call("GET", "/api/projects/trip/manual"));
    REQUIRE(tasks["tasks"].size() == 1);
    CHECK(tasks["tasks"][0]["status"] == "menunggu");
    auto prompt = f.call("GET", "/api/projects/trip/manual/thumbnail_text/prompt");
    CHECK(prompt.status == 200);
    CHECK(prompt.content_type == "text/markdown; charset=utf-8");
    CHECK(prompt.body == "# Teks thumbnail");
    CHECK(f.call("GET", "/api/projects/trip/manual/lain/prompt").status == 404);
    auto wrong = f.call("POST", "/api/projects/trip/manual/thumbnail_text/answer", "Ini: {\"teks\": []}");
    CHECK(wrong.status == 422);
    CHECK_THAT(ApiFixture::body(wrong)["error"]["detail"].get<std::string>(), ContainsSubstring("texts"));
    auto ok = f.call("POST", "/api/projects/trip/manual/thumbnail_text/answer",
                     json{{"text", "```json\n{\"texts\": [\"PANTAI!\"]}\n```"}}.dump());
    REQUIRE(ok.status == 200);
    CHECK(ApiFixture::body(ok)["answer"]["texts"][0] == "PANTAI!");
    CHECK(ApiFixture::body(ok)["job"].is_null());  // nothing was waiting

    // A job that waits for the answer continues once it is given (or skipped).
    f.waits = 1;
    models::Job run;
    run.project = "trip";
    run.stage = "semua";
    REQUIRE(f.jobs.submit(run));
    REQUIRE(f.jobs.wait_idle(5s));
    auto listed = ApiFixture::body(f.call("GET", "/api/jobs", "", {{"project", "trip"}}));
    CHECK(listed.dump().find("menunggu_jawaban") != std::string::npos);
    auto resumed = f.call("POST", "/api/projects/trip/manual/thumbnail_text/skip");
    REQUIRE(resumed.status == 200);
    CHECK(ApiFixture::body(resumed)["job"]["stage"] == "semua");
    REQUIRE(f.jobs.wait_idle(5s));
    CHECK(f.executed.size() == 2);
    auto reopened = f.call("POST", "/api/projects/trip/manual/thumbnail_text/reopen");
    CHECK(reopened.status == 200);
    CHECK(ApiFixture::body(reopened)["status"] == "menunggu");
    CHECK(f.call("POST", "/api/projects/trip/manual/lain/reopen").status == 404);
    CHECK(f.call("POST", "/api/projects/trip/manual/thumbnail_text/skip").status == 200);
    CHECK(f.call("POST", "/api/projects/trip/manual/lain/skip").status == 404);
    CHECK(f.call("GET", "/api/projects/tidak-ada/manual").status == 404);

    CHECK(ApiFixture::body(f.call("GET", "/api/eval/history"))["runs"].empty());
    auto fb = f.call("POST", "/api/feedback",
                     json{{"project", "trip"},
                          {"target", "judul"},
                          {"rating", "tidak_suka"},
                          {"note", "Kepanjangan"},
                          {"format", "panduan_keluarga"}}
                         .dump());
    REQUIRE(fb.status == 201);
    CHECK(ApiFixture::body(fb)["rating"] == "tidak_suka");
    CHECK(ApiFixture::body(f.call("GET", "/api/feedback", "", {{"project", "trip"}}))["items"].size() == 1);
    CHECK(f.call("GET", "/api/feedback", "", {{"project", "../x"}}).status == 400);
    CHECK(f.call("POST", "/api/feedback", json{{"project", "trip"}, {"target", "judul"}, {"rating", "biasa"}}.dump())
              .status == 400);
    CHECK(f.call("POST", "/api/feedback", json{{"project", "trip"}, {"target", "musik"}, {"rating", "suka"}}.dump())
              .status == 400);
    CHECK(f.call("POST", "/api/feedback", json{{"project", ""}}.dump()).status == 400);
    CHECK(f.call("POST", "/api/feedback", "x").status == 400);

    auto added = f.call("POST", "/api/fewshot/youtube_metadata",
                        json{{"project", "trip"}, {"note", "Favorit"}, {"output", {{"titles", {"A"}}}}}.dump());
    REQUIRE(added.status == 201);
    const auto id = ApiFixture::body(added)["id"].get<std::string>();
    CHECK(ApiFixture::body(f.call("GET", "/api/fewshot/youtube_metadata"))["examples"].size() == 1);
    CHECK(f.call("POST", "/api/fewshot/youtube_metadata", json{{"project", "../x"}, {"output", json::object()}}.dump())
              .status == 400);
    CHECK(f.call("POST", "/api/fewshot/youtube_metadata", "x").status == 400);
    CHECK(f.call("GET", "/api/fewshot/tidak_ada").status == 404);
    CHECK(f.call("DELETE", "/api/fewshot/youtube_metadata").status == 400);
    CHECK(f.call("DELETE", "/api/fewshot/youtube_metadata", "", {{"id", id}}).status == 200);
    CHECK(f.call("DELETE", "/api/fewshot/youtube_metadata", "", {{"id", id}}).status == 404);
}

TEST_CASE("every API route is documented in docs/openapi.yaml", "[server][api][docs]") {
    ApiFixture f;
    std::ifstream in(std::string(TC_DOCS_DIR) + "/openapi.yaml");
    REQUIRE(in);
    std::set<std::pair<std::string, std::string>> documented;
    const std::regex path_line(R"(^  ['"]?(/[^:'"]*)['"]?:\s*$)");
    const std::regex method_line(R"(^    (get|post|put|patch|delete):\s*$)");
    std::string current;
    for (std::string line; std::getline(in, line);) {
        std::smatch m;
        if (std::regex_match(line, m, path_line)) {
            current = m[1];
        } else if (std::regex_match(line, m, method_line) && !current.empty()) {
            std::string method = m[1];
            std::ranges::transform(method, method.begin(), [](unsigned char c) { return std::toupper(c); });
            documented.insert({method, current});
        }
    }
    const auto routes = f.api.routes();
    for (const auto& route : routes) {
        INFO(route.first << " " << route.second);
        CHECK(documented.contains(route));
    }
    for (const auto& [method, path] : documented) {
        if (path.starts_with("/api")) {
            INFO("documented but not implemented: " << method << " " << path);
            CHECK(std::ranges::find(routes, std::pair{method, path}) != routes.end());
        }
    }
}

TEST_CASE("API project log returns the last lines", "[server][api]") {
    ApiFixture f;
    CHECK(f.call("GET", "/api/projects/trip/log").status == 200);
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/log"))["lines"].empty());
    std::string text;
    for (int i = 1; i <= 300; ++i) {
        text += "baris " + std::to_string(i) + "\n";
    }
    test::write_file(f.paths.project_logs_dir("trip") / "travelcut.log", text);
    auto all = ApiFixture::body(f.call("GET", "/api/projects/trip/log"))["lines"];
    REQUIRE(all.size() == 200);
    CHECK(all.front() == "baris 101");
    CHECK(all.back() == "baris 300");
    auto few = ApiFixture::body(f.call("GET", "/api/projects/trip/log", "", {{"lines", "3"}}))["lines"];
    CHECK(few == json::array({"baris 298", "baris 299", "baris 300"}));
    CHECK(f.call("GET", "/api/projects/trip/log", "", {{"lines", "0"}}).status == 400);
    CHECK(f.call("GET", "/api/projects/trip/log", "", {{"lines", "x"}}).status == 400);
    CHECK(f.call("GET", "/api/projects/tidak-ada/log").status == 404);
}

TEST_CASE("API sample project for the first-run tour", "[server][api]") {
    ApiFixture f;
    auto info = ApiFixture::body(f.call("GET", "/api/sample-project"));
    CHECK(info["exists"] == false);
    CHECK(info["samples_dir"].is_null());
    CHECK(info["project_id"] == kSampleProjectId);

    auto made = f.call("POST", "/api/sample-project", "{}");
    CHECK(made.status == 201);
    CHECK(ApiFixture::body(made)["id"] == kSampleProjectId);
    CHECK(f.call("POST", "/api/sample-project").status == 201);  // empty body is fine
    auto no_samples = f.call("POST", "/api/sample-project", R"({"use_samples":true})");
    CHECK(no_samples.status == 404);
    CHECK(f.sample_calls == std::vector<bool>{false, false});
    CHECK(f.call("POST", "/api/sample-project", "[").status == 400);
}

namespace {

const char* const kBriefJson = R"({"destination": "Pantai Contoh Fiktif", "start_date": "2026-07-10", "days": 2,
  "members": [{"name": "Ayah Contoh", "role": "Ayah", "age": 38}], "activities": ["snorkeling"],
  "location_notes": "Tiket Rp10.000."})";

void make_beach(ApiFixture& f) {
    auto p = load_project(f.paths, f.project);
    REQUIRE(p);
    p->theme = models::Theme::Beach;
    REQUIRE(save_project(f.paths, *p));
}

}  // namespace

TEST_CASE("shot list API: brief, generate, edit, tick, sync, export", "[server][api][shots]") {
    ApiFixture f;
    make_beach(f);
    CHECK(f.call("GET", "/api/projects/trip/brief").status == 404);
    CHECK(f.call("GET", "/api/projects/trip/shotlist").status == 404);
    CHECK(f.call("POST", "/api/projects/trip/shotlist/generate").status == 404);  // no brief yet
    CHECK(f.call("POST", "/api/projects/trip/brief", R"({"destination": 5})").status == 422);
    CHECK(f.call("POST", "/api/projects/trip/brief", "{bukan json").status == 400);

    const auto saved = f.call("POST", "/api/projects/trip/brief", kBriefJson);
    REQUIRE(saved.status == 200);
    CHECK(ApiFixture::body(saved).at("schema_version") == 1);
    CHECK(ApiFixture::body(saved).at("trip_type") == "syuting_penuh");  // from the project
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/brief")).at("days") == 2);

    const auto job = f.call("POST", "/api/projects/trip/shotlist/generate", R"({"no_ai": true})");
    REQUIRE(job.status == 202);
    CHECK(ApiFixture::body(job).at("stage") == "shotlist");
    CHECK(ApiFixture::body(job).at("no_ai") == true);
    // The generic stage endpoint does not take shot jobs: they have their own.
    CHECK(f.call("POST", "/api/projects/trip/stages/shotlist/run").status == 400);

    // What the job would do.
    {
        auto ctx = f.ctx();
        ShotPlanStage stage(
            [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
                return make_error(ErrorCode::Network, "tidak dipakai");
            },
            false);
        REQUIRE(stage.run(ctx));
    }
    auto got = ApiFixture::body(f.call("GET", "/api/projects/trip/shotlist"));
    CHECK(got.at("brief_changed") == false);
    auto list = got.at("shotlist");
    CHECK(list.at("revision") == 0);
    CHECK(list.at("subtypes") == json::array({"pasir_putih"}));
    const std::string first = list.at("items").at(0).at("id");

    // Tick online.
    auto ticked = f.call("PATCH", "/api/projects/trip/shotlist/items/" + first, R"({"checked": true, "note": "ok"})");
    REQUIRE(ticked.status == 200);
    CHECK(ApiFixture::body(ticked).at("revision") == 1);
    CHECK(ApiFixture::body(ticked).at("items").at(0).at("checked") == true);
    CHECK(f.call("PATCH", "/api/projects/trip/shotlist/items/" + first, R"({"warna": 1})").status == 400);
    CHECK(f.call("PATCH", "/api/projects/trip/shotlist/items/" + first, R"({"checked": "ya"})").status == 400);
    CHECK(f.call("PATCH", "/api/projects/trip/shotlist/items/hilang", R"({"checked": true})").status == 409);
    // An old offline change for the same item loses against the newer online tick.
    CHECK(f.call("PATCH", "/api/projects/trip/shotlist/items/" + first,
                 R"({"checked": false, "changed_at": "2026-07-10T08:00:00Z"})")
              .status == 409);

    // Offline sync: several changes at once.
    const auto second = list.at("items").at(1).at("id").get<std::string>();
    const auto synced =
        f.call("POST", "/api/projects/trip/shotlist/sync",
               json{{"changes",
                     {{{"item_id", second}, {"checked", true}, {"changed_at", "2030-01-01T00:00:00Z"}},
                      {{"item_id", "hilang"}, {"checked", true}, {"changed_at", "2030-01-01T00:00:00Z"}}}}}
                   .dump());
    REQUIRE(synced.status == 200);
    const auto sync_body = ApiFixture::body(synced);
    CHECK(sync_body.at("applied") == 1);
    CHECK(sync_body.at("conflicts").size() == 1);
    CHECK(sync_body.at("shotlist").at("revision") == 2);
    CHECK(f.call("POST", "/api/projects/trip/shotlist/sync", R"({"changes": 3})").status == 400);
    CHECK(f.call("POST", "/api/projects/trip/shotlist/sync", R"({"changes": [{"checked": true}]})").status == 400);

    // Edit the whole list: needs the current revision.
    auto edited = sync_body.at("shotlist");
    edited["items"][0]["description"] = "Reaksi kakak melihat laut biru";
    auto put = f.call("PUT", "/api/projects/trip/shotlist", edited.dump());
    REQUIRE(put.status == 200);
    CHECK(ApiFixture::body(put).at("revision") == 3);
    CHECK(f.call("PUT", "/api/projects/trip/shotlist", edited.dump()).status == 409);
    auto broken = ApiFixture::body(put);
    broken["items"] = json::array();
    CHECK(f.call("PUT", "/api/projects/trip/shotlist", broken.dump()).status == 422);
    broken["items"] = ApiFixture::body(put).at("items");
    broken["items"].erase(0);
    const auto invalid = f.call("PUT", "/api/projects/trip/shotlist", broken.dump());
    CHECK(invalid.status == 422);
    CHECK_THAT(invalid.body, ContainsSubstring("wajib"));

    const auto md = f.call("GET", "/api/projects/trip/shotlist/export");
    REQUIRE(md.status == 200);
    CHECK(md.content_type == "text/markdown; charset=utf-8");
    CHECK_THAT(md.body, ContainsSubstring("- [x]"));

    // The brief changes: the GUI says the list is out of date.
    auto longer = json::parse(kBriefJson);
    longer["days"] = 3;
    REQUIRE(f.call("POST", "/api/projects/trip/brief", longer.dump()).status == 200);
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/shotlist")).at("brief_changed") == true);

    const auto detail = ApiFixture::body(f.call("GET", "/api/projects/trip"));
    CHECK(detail.at("shots").at("has_brief") == true);
    CHECK(detail.at("shots").at("has_shotlist") == true);
    CHECK_FALSE(detail.at("shots").contains("gap_report_at"));

    const auto templates = ApiFixture::body(f.call("GET", "/api/shot-templates")).at("templates");
    REQUIRE(templates.size() == 2);
    CHECK(templates.at(1).at("id") == "pegunungan");
    CHECK(templates.at(1).at("subtypes").size() == 6);
}

TEST_CASE("gap report API", "[server][api][shots]") {
    ApiFixture f;
    make_beach(f);
    CHECK(f.call("GET", "/api/projects/trip/gap-report").status == 404);
    CHECK(f.call("POST", "/api/projects/trip/gap-report").status == 404);  // no shot list
    REQUIRE(f.call("POST", "/api/projects/trip/brief", kBriefJson).status == 200);
    {
        auto ctx = f.ctx();
        ShotPlanStage stage(
            [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
                return make_error(ErrorCode::Network, "tidak dipakai");
            },
            false);
        REQUIRE(stage.run(ctx));
    }
    const auto job = f.call("POST", "/api/projects/trip/gap-report", "{}");
    REQUIRE(job.status == 202);
    CHECK(ApiFixture::body(job).at("stage") == "evaluasi");
    CHECK(ApiFixture::body(job).at("no_ai") == false);

    REQUIRE(save_document(f.project_dir() / "scenes.json", models::SceneList{}));
    {
        auto ctx = f.ctx();
        GapStage stage(
            [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
                return make_error(ErrorCode::Network, "tidak dipakai");
            },
            false);
        REQUIRE(stage.run(ctx));
    }
    const auto got = ApiFixture::body(f.call("GET", "/api/projects/trip/gap-report"));
    CHECK(got.at("report").at("shotlist_revision") == 1);
    CHECK_THAT(got.at("markdown").get<std::string>(), ContainsSubstring("# Laporan kekurangan footage"));
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip")).at("shots").contains("gap_report_at"));
}

TEST_CASE("the job executor makes shot lists and evaluates footage", "[server][api][shots]") {
    test::StageFixture f;
    auto p = load_project(f.paths, f.project);
    p->theme = models::Theme::Mountain;
    REQUIRE(save_project(f.paths, *p));
    auto executor = make_job_executor(f.paths, [&]() -> Result<Config> { return f.config; });
    models::Job job;
    job.project = f.project;
    job.stage = "shotlist";
    job.no_ai = true;
    auto missing = executor(job, {}, {});
    REQUIRE_FALSE(missing);
    CHECK_THAT(missing.error().message, ContainsSubstring("Brief"));
    models::Brief b;
    b.destination = "Kebun teh contoh";
    b.start_date = "2026-08-01";
    b.days = 1;
    b.members = {{"Ibu", "Ibu", 35}};
    REQUIRE(save_brief(f.paths, f.project, b));
    REQUIRE(executor(job, {}, {}));
    auto list = load_shot_list(f.paths, f.project);
    REQUIRE(list);
    CHECK(list->subtypes == std::vector<std::string>{"kebun_teh"});
    job.stage = "evaluasi";
    auto gaps = executor(job, {}, {});
    REQUIRE_FALSE(gaps);
    CHECK_THAT(gaps.error().message, ContainsSubstring("--to analyze"));
    CHECK(is_job_stage("shotlist"));
    CHECK(is_job_stage("evaluasi"));
    {
        auto lock = lock_project(f.paths, f.project);
        REQUIRE(lock);
        auto busy = run_shot_job(f.paths, f.config, {f.project, kShotListJob, false, false}, *f.log, {}, {});
        CHECK(busy.error().code == ErrorCode::Conflict);  // the CLI does not wait
    }
}

TEST_CASE("publishing a project records its shot history", "[server][api][shots]") {
    ApiFixture f;
    REQUIRE(save_document(f.project_dir() / models::edit_plan_file("panduan_keluarga"), ApiFixture::valid_plan()));
    models::SceneList scenes;
    models::Scene s;
    s.id = "s1";
    s.clip_id = "a";
    s.end_s = 40;
    s.category = models::ShotCategory::Reaction;
    scenes.scenes = {s};
    REQUIRE(save_document(f.project_dir() / "scenes.json", scenes));
    REQUIRE(f.call("PATCH", "/api/projects/trip/status", R"({"status": "tayang"})").status == 200);
    auto history = load_document<models::ShotHistory>(f.paths.shot_history_file());
    REQUIRE(history);
    REQUIRE(history->videos.size() == 1);
    CHECK(history->videos[0].used_s.at("reaksi") > 0);
}

TEST_CASE("format API: list, read, save with checks, reset", "[server][api][format]") {
    ApiFixture f;
    const auto list = ApiFixture::body(f.call("GET", "/api/formats"));
    REQUIRE(list.size() >= 5);
    const auto shorts = std::ranges::find_if(list, [](const json& x) { return x.at("id") == "shorts"; });
    REQUIRE(shorts != list.end());
    CHECK(shorts->at("outputs") == 3);
    CHECK(shorts->at("aspect") == "9:16");
    CHECK(shorts->at("customized") == false);

    auto doc = ApiFixture::body(f.call("GET", "/api/formats/sinematik"));
    CHECK(doc.at("builtin") == true);
    CHECK(doc.at("issues").empty());
    CHECK(f.call("GET", "/api/formats/..%2Fconfig").status == 404);
    CHECK(f.call("GET", "/api/formats/tidak_ada").status == 404);

    json format = doc.at("format");
    format["target_duration_s"] = 200;
    const auto saved = f.call("PUT", "/api/formats/sinematik", format.dump());
    REQUIRE(saved.status == 200);
    CHECK(ApiFixture::body(f.call("GET", "/api/formats/sinematik")).at("format").at("target_duration_s") == 200);
    const auto after = ApiFixture::body(f.call("GET", "/api/formats"));
    CHECK(std::ranges::find_if(after, [](const json& x) { return x.at("id") == "sinematik"; })->at("customized") ==
          true);

    format["sections"][0]["share"] = 0.9;
    const auto bad = f.call("PUT", "/api/formats/sinematik", format.dump());
    CHECK(bad.status == 422);
    CHECK_THAT(bad.body, ContainsSubstring("100%"));
    CHECK(f.call("PUT", "/api/formats/Bad%20Id", format.dump()).status == 400);

    // A broken file written by hand is listed with its problem and shown in the editor.
    test::write_file(f.paths.data_dir() / "formats" / "rusak.yaml",
                     "schema_version: 1\nid: rusak\nname: Rusak\naspect: \"16:9\"\ntarget_duration_s: 100\n"
                     "sections:\n  - {id: a, title: A, share: 0.5}\nmusic_moods: [santai]\n");
    const auto listed = ApiFixture::body(f.call("GET", "/api/formats"));
    CHECK(std::ranges::find_if(listed, [](const json& x) { return x.at("id") == "rusak"; })->at("valid") == false);
    const auto broken = ApiFixture::body(f.call("GET", "/api/formats/rusak"));
    REQUIRE_FALSE(broken.at("issues").empty());
    CHECK(broken.at("issues")[0].at("field") == "sections");

    const auto reset = f.call("DELETE", "/api/formats/sinematik");
    REQUIRE(reset.status == 200);
    CHECK(ApiFixture::body(reset).at("reset") == true);
    CHECK(ApiFixture::body(f.call("GET", "/api/formats/sinematik")).at("format").at("target_duration_s") == 180);
    CHECK(f.call("DELETE", "/api/formats/sinematik").status == 404);  // nothing left to remove

    // A user format still used by a project cannot be removed.
    auto own = doc.at("format");
    own["id"] = "milik_sendiri";
    REQUIRE(f.call("PUT", "/api/formats/milik_sendiri", own.dump()).status == 200);
    REQUIRE(f.call("PATCH", "/api/projects/trip/formats", R"({"extra_formats": ["milik_sendiri"]})").status == 200);
    CHECK(f.call("DELETE", "/api/formats/milik_sendiri").status == 409);
}

TEST_CASE("project formats and outputs API", "[server][api][format]") {
    ApiFixture f;
    CHECK(f.call("PATCH", "/api/projects/trip/formats", R"({"extra_formats": ["tidak_ada"]})").status == 404);
    CHECK(f.call("PATCH", "/api/projects/trip/formats", R"({"extra_formats": [1]})").status == 400);
    const auto changed = f.call("PATCH", "/api/projects/trip/formats", R"({"extra_formats": ["shorts"]})");
    REQUIRE(changed.status == 200);
    CHECK(ApiFixture::body(changed).at("extra_formats") == json::array({"shorts"}));

    auto plan = ApiFixture::valid_plan();
    plan.format = "shorts-2";
    plan.title = "Ombak pertama";
    REQUIRE(save_document(f.project_dir() / "edit_plan.shorts-2.json", plan));
    models::RenderInfo info;
    info.format = "shorts-2";
    info.width = 1080;
    info.height = 1920;
    info.sections = {{"hook", "Hook", 0.0, 9.0}};
    info.output = "output/trip.shorts-2.mp4";
    info.duration_s = 45.0;
    info.rendered_at = "2026-07-20T10:00:00Z";
    const auto info_saved = save_document(f.project_dir() / models::render_info_file("shorts-2", false), info);
    INFO((info_saved ? std::string() : info_saved.error().message + " " + info_saved.error().detail));
    REQUIRE(info_saved);

    const auto outputs = ApiFixture::body(f.call("GET", "/api/projects/trip/outputs"));
    REQUIRE(outputs.size() == 4);
    CHECK(outputs[0].at("main") == true);
    CHECK_FALSE(outputs[0].contains("plan"));
    CHECK(outputs[2].at("id") == "shorts-2");
    CHECK(outputs[2].at("label") == "Shorts 2");
    CHECK(outputs[2].at("aspect") == "9:16");
    CHECK(outputs[2].at("title") == "Ombak pertama");
    CHECK(outputs[2].at("plan").at("sections") == 3);
    CHECK(outputs[2].at("renders")[0].at("url") == "/media/trip/output/trip.shorts-2.mp4");
    CHECK(f.call("GET", "/api/projects/tidak-ada/outputs").status == 404);
}

TEST_CASE("costs, kids rating, locations and sun API", "[server][api][trip]") {
    ApiFixture f;
    auto empty = ApiFixture::body(f.call("GET", "/api/projects/trip/costs"));
    CHECK(empty.at("costs").at("items").empty());
    CHECK(empty.at("summary").at("total_text") == "Rp 0");

    const auto saved = f.call("PUT", "/api/projects/trip/costs",
                              R"({"currency": "IDR", "people": 4, "items": [
                                  {"category": "transportasi", "description": "Bensin", "amount": 300000},
                                  {"category": "tiket", "description": "Tiket", "amount": 40000}]})");
    REQUIRE(saved.status == 200);
    const auto costs = ApiFixture::body(f.call("GET", "/api/projects/trip/costs"));
    CHECK(costs.at("summary").at("total") == 340000);
    CHECK(costs.at("summary").at("per_person") == 85000);
    CHECK(costs.at("summary").at("per_category")[0].at("label") == "Transportasi");
    CHECK(f.call("PUT", "/api/projects/trip/costs", R"({"items": [{"category": "x"}]})").status == 422);
    CHECK(f.call("PUT", "/api/projects/trip/costs", "bukan json").status == 400);
    CHECK(f.call("GET", "/api/projects/tidak-ada/costs").status == 404);

    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/kids-rating")).at("kids").empty());
    REQUIRE(f.call("PUT", "/api/projects/trip/kids-rating",
                   R"({"kids": [{"role": "Kakak", "scores": {"fun": 5, "food": 4, "scenery": 5, "tiredness": 2}}]})")
                .status == 200);
    CHECK(ApiFixture::body(f.call("GET", "/api/projects/trip/kids-rating")).at("kids")[0].at("role") == "Kakak");
    CHECK(f.call("PUT", "/api/projects/trip/kids-rating", "[]").status == 422);

    CHECK(ApiFixture::body(f.call("GET", "/api/locations")).at("locations").empty());
    REQUIRE(f.call("PUT", "/api/locations",
                   R"({"locations": [{"id": "pantai-contoh", "name": "Pantai Contoh", "theme": "pantai",
                       "latitude": -8.02, "longitude": 110.32}]})")
                .status == 200);
    CHECK(ApiFixture::body(f.call("GET", "/api/locations")).at("locations")[0].contains("updated_at"));
    CHECK(f.call("PUT", "/api/locations",
                 R"({"locations": [{"id": "a", "name": "A", "theme": "pantai", "latitude": 1}]})")
              .status == 422);

    const auto sun = f.call("GET", "/api/sun", "", {{"lat", "-6.2"}, {"lon", "106.85"}, {"date", "2026-07-10"}});
    REQUIRE(sun.status == 200);
    const auto times = ApiFixture::body(sun);
    // Reference 06:04.4 and 17:51.3 (see test_suncalc.cpp); shown to the minute.
    CHECK_THAT(times.at("sunrise").get<std::string>(), ContainsSubstring("06:0"));
    CHECK_THAT(times.at("sunset").get<std::string>(), ContainsSubstring("17:5"));
    CHECK(times.at("golden_morning").at("start").get<std::string>() < times.at("golden_morning").at("end"));
    const auto polar = ApiFixture::body(
        f.call("GET", "/api/sun", "", {{"lat", "69.65"}, {"lon", "18.96"}, {"date", "2026-06-21"}, {"tz", "2"}}));
    CHECK(polar.at("sunrise").is_null());
    CHECK(polar.at("golden_morning").is_null());
    CHECK(f.call("GET", "/api/sun", "", {{"lat", "abc"}, {"lon", "1"}}).status == 400);
    CHECK(f.call("GET", "/api/sun", "", {{"lon", "1"}}).status == 400);
    CHECK(f.call("GET", "/api/sun", "", {{"lat", "95"}, {"lon", "1"}}).status == 400);
    CHECK(f.call("GET", "/api/sun", "", {{"lat", "1"}, {"lon", "1"}, {"date", "kemarin"}}).status == 400);
    CHECK(f.call("GET", "/api/sun", "", {{"lat", "1"}, {"lon", "1"}}).status == 200);  // today
}

TEST_CASE("a shot list adds format shots and sun times of the chosen location", "[server][api][shots][format]") {
    ApiFixture f;
    make_beach(f);
    REQUIRE(f.call("PATCH", "/api/projects/trip/formats", R"({"extra_formats": ["shorts"]})").status == 200);
    REQUIRE(f.call("PUT", "/api/locations",
                   R"({"locations": [{"id": "pantai-contoh", "name": "Pantai Contoh", "theme": "pantai",
                       "latitude": -6.2, "longitude": 106.85}]})")
                .status == 200);
    auto brief = json::parse(kBriefJson);
    brief["location_id"] = "pantai-contoh";
    brief["utc_offset_h"] = 7;
    REQUIRE(f.call("POST", "/api/projects/trip/brief", brief.dump()).status == 200);
    auto ctx = f.ctx();
    ShotPlanStage stage(
        [](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
            return make_error(ErrorCode::Network, "tidak dipakai");
        },
        false);
    REQUIRE(stage.run(ctx));
    auto list = load_document<models::ShotList>(f.project_dir() / "shotlist.json");
    REQUIRE(list);
    CHECK(list->location_name == "Pantai Contoh");
    REQUIRE(list->sun.size() == 2);
    CHECK(list->sun[0].date == "2026-07-10");
    CHECK_THAT(list->sun[0].sunrise, ContainsSubstring("06:0"));
    CHECK(list->sun[1].date == "2026-07-11");
    CHECK_FALSE(list->sun[0].golden_evening.empty());
    const auto vertical = std::ranges::find_if(list->items, [](const models::ShotItem& i) {
        return i.orientation == models::Orientation::Portrait && i.id.find("shorts") != std::string::npos;
    });
    CHECK(vertical != list->items.end());
}

TEST_CASE("calendar, work time, family review and project plan API", "[api][calendar]") {
    ApiFixture f;
    {  // a fixed creation day, so the review period does not depend on when the test runs
        auto p = *load_project(f.paths, f.project);
        p.created_at = "2026-11-01T08:00:00Z";
        REQUIRE(save_project(f.paths, p));
    }
    // Plan the trip and the upload date.
    auto r = f.call("PATCH", "/api/projects/trip",
                    R"({"trip_start":"2026-11-28","trip_end":"2026-11-29","trip_type":"santai"})");
    REQUIRE(r.status == 200);
    CHECK(ApiFixture::body(r)["trip_type"] == "santai");
    CHECK(f.call("PATCH", "/api/projects/trip", R"({"trip_end":"2026-11-01"})").status == 400);
    CHECK(f.call("PATCH", "/api/projects/trip", R"({"id":"lain"})").status == 400);
    CHECK(f.call("PATCH", "/api/projects/tidak-ada", "{}").status == 404);

    // terjadwal without a date is explained; with a date it still needs the quality check.
    r = f.call("PATCH", "/api/projects/trip/status", R"({"status":"terjadwal"})");
    CHECK(r.status == 422);
    CHECK_THAT(r.body, ContainsSubstring("tanggal tayang"));
    r = f.call("PATCH", "/api/projects/trip/status", R"({"status":"tayang","upload_date":"2026-12-20"})");
    REQUIRE(r.status == 200);
    CHECK(ApiFixture::body(r)["upload_date"] == "2026-12-20");

    // Work time: a manual entry and active time measured by the web app.
    r = f.call("POST", "/api/projects/trip/worklog", R"({"step":"rencana_edit","minutes":45,"note":"hook"})",
               {{"today", "2026-12-14"}});
    REQUIRE(r.status == 200);
    CHECK(ApiFixture::body(r)["summary"]["manual_min"] == 45.0);
    r = f.call("POST", "/api/projects/trip/worklog", R"({"step":"klip_scene","seconds":120,"source":"otomatis"})",
               {{"today", "2026-12-14"}});
    REQUIRE(r.status == 200);
    CHECK(ApiFixture::body(r)["summary"]["auto_min"] == 2.0);
    CHECK(f.call("POST", "/api/projects/trip/worklog", R"({"step":"klip_scene","seconds":900,"source":"otomatis"})")
              .status == 400);
    CHECK(f.call("POST", "/api/projects/trip/worklog", R"({"step":"tidur","minutes":5})").status == 400);
    CHECK(f.call("POST", "/api/projects/trip/worklog", R"({"step":"preview","minutes":5})", {{"today", "besok"}})
              .status == 400);
    CHECK(f.call("POST", "/api/projects/tidak-ada/worklog", R"({"step":"preview","minutes":5})").status == 404);
    r = f.call("GET", "/api/projects/trip/worklog");
    REQUIRE(r.status == 200);
    auto log = ApiFixture::body(r);
    CHECK(log["manual"].size() == 2);
    CHECK(log["manual"][1]["source"] == "otomatis");
    CHECK(log["summary"]["steps"]["klip_scene"] == 2.0);
    CHECK(log["steps"].size() == 11);
    CHECK(f.call("GET", "/api/projects/tidak-ada/worklog").status == 404);

    // The calendar of the month, with the bank and the hours per video.
    r = f.call("GET", "/api/calendar", "", {{"month", "2026-11"}, {"today", "2026-12-14"}});
    REQUIRE(r.status == 200);
    auto cal = ApiFixture::body(r);
    CHECK(cal["month"] == "2026-11");
    CHECK(cal["today"] == "2026-12-14");
    REQUIRE(cal["events"].size() == 1);
    CHECK(cal["events"][0]["detail"] == "trip santai");
    CHECK(cal["bank"]["count"] == 0);
    CHECK(cal["notes"][0]["kind"] == "bank");
    CHECK(cal["work"]["counted"] == 1);
    CHECK(cal["work"]["avg_hours"] == 0.8);
    CHECK(cal["steps"].size() == 11);
    CHECK(cal["rhythm"]["cycle_days"] == 14);
    CHECK(f.call("GET", "/api/calendar", "", {{"month", "nov"}}).status == 400);
    CHECK(f.call("GET", "/api/calendar", "", {{"today", "2026-13-01"}}).status == 400);
    CHECK(f.call("GET", "/api/calendar").status == 200);  // the server's own date

    // The family review: the period runs from the creation of the first project.
    r = f.call("GET", "/api/reviews", "", {{"today", "2026-12-31"}});
    REQUIRE(r.status == 200);
    CHECK(ApiFixture::body(r)["reviews"].empty());
    CHECK(ApiFixture::body(r)["current"]["stats"]["published"] == 1);
    CHECK(f.call("POST", "/api/reviews", R"({"still_fun":"mungkin"})").status == 400);
    CHECK(f.call("POST", "/api/reviews", R"({"still_fun":"ya"})", {{"today", "x"}}).status == 400);
    r = f.call("POST", "/api/reviews", R"({"still_fun":"lumayan","keep":"trip santai","change":"kurangi drone"})",
               {{"today", "2026-12-31"}});
    REQUIRE(r.status == 201);
    CHECK(ApiFixture::body(r)["still_fun"] == "lumayan");
    CHECK(ApiFixture::body(f.call("GET", "/api/reviews", "", {{"today", "2026-12-31"}}))["reviews"].size() == 1);
    CHECK(fs::exists(f.paths.reviews_file()));

    f.config_ok = false;
    CHECK(f.call("GET", "/api/calendar").status == 422);
    CHECK(f.call("GET", "/api/reviews").status == 422);
    CHECK(f.call("POST", "/api/reviews", R"({"still_fun":"ya"})").status == 422);
}

TEST_CASE("Bank Musik API: list, edits, proof, upload and background work", "[server][api][music]") {
    ApiFixture f;
    f.config.music.min_tracks_per_mood = 1;
    f.config.music.moods = {{"pantai_ceria", "Pantai ceria", 100, 130, "ukulele", {}},
                            {"haru", "Haru", 60, 85, "piano", {}}};
    f.config.music.story_parts = {{"pembuka", "Pembuka", {"hook"}}};
    models::MusicLibrary lib;
    models::MusicTrack t;
    t.id = "ombak";
    t.file = "ombak.mp3";
    t.title = "Ombak";
    t.moods = {"pantai_ceria"};
    lib.tracks.push_back(t);
    REQUIRE(save_document(f.paths.music_library_file(), lib));
    test::write_file(f.paths.music_library_dir() / "ombak.mp3", "mp3");
    models::MusicHistory history;
    history.uses.push_back({"trip", "panduan_keluarga", "ombak", "2026-07-01T00:00:00Z"});
    REQUIRE(save_document(f.paths.music_history_file(), history));

    auto listed = ApiFixture::body(f.call("GET", "/api/music"));
    REQUIRE(listed["tracks"].size() == 1);
    CHECK(listed["schema_version"] == 2);
    const auto& track = listed["tracks"][0];
    CHECK(track["usable"] == false);
    CHECK(track["file_exists"] == true);
    CHECK(track["license_missing"].size() == 5);
    CHECK(track["usage"]["uses"] == 1);
    CHECK(track["usage"]["last_used"] == "2026-07-01T00:00:00Z");
    CHECK(listed["stock"]["moods"][0]["incomplete"] == 1);
    CHECK(listed["stock"]["moods"][1]["short_by"] == 1);
    CHECK(listed["moods"].size() == 2);
    CHECK(listed["sources"][0]["label"] == "YouTube Audio Library");
    CHECK(listed["suggestions"].is_null());
    CHECK(listed["job"]["running"] == false);
    CHECK(listed["inbox"].empty());

    auto patched = f.call("PATCH", "/api/music/ombak",
                          json{{"source", "youtube_audio_library"},
                               {"license", "YouTube Audio Library"},
                               {"source_url", "https://studio.youtube.com/audio"},
                               {"credit", "Musik: Ombak"},
                               {"moods", {"haru"}}}
                              .dump());
    CHECK(patched.status == 200);
    CHECK(ApiFixture::body(patched)["moods_by"] == "pengguna");
    CHECK(f.call("PATCH", "/api/music/ombak", json{{"moods", {"disko"}}}.dump()).status == 400);
    CHECK(f.call("PATCH", "/api/music/hilang", json{{"title", "x"}}.dump()).status == 404);
    CHECK(f.call("PATCH", "/api/music/ombak", "x").status == 400);

    auto proof = f.call("PUT", "/api/music/ombak/proof", "%PDF", {{"name", "bukti.pdf"}});
    CHECK(proof.status == 200);
    CHECK(ApiFixture::body(proof)["proof_file"] == "ombak.lisensi.pdf");
    CHECK(f.call("PUT", "/api/music/ombak/proof", "x", {{"name", "bukti.exe"}}).status == 400);
    listed = ApiFixture::body(f.call("GET", "/api/music"));
    CHECK(listed["tracks"][0]["usable"] == true);
    CHECK(listed["stock"]["moods"][1]["usable"] == 1);

    auto upload = f.call("POST", "/api/music/upload", "mp3", {{"name", "Lagu Baru.mp3"}});
    CHECK(upload.status == 201);
    CHECK(ApiFixture::body(upload)["name"] == "Lagu Baru.mp3");
    CHECK(f.call("POST", "/api/music/upload", "x", {{"name", "a.exe"}}).status == 400);
    listed = ApiFixture::body(f.call("GET", "/api/music"));
    REQUIRE(listed["inbox"].size() == 1);
    CHECK(listed["inbox"][0]["song"] == true);
    CHECK(listed["inbox"][0]["settling"] == false);

    CHECK(f.call("POST", "/api/music/import").status == 202);
    REQUIRE(f.music.wait_idle(std::chrono::seconds(5)));
    CHECK(f.call("POST", "/api/music/ombak/label").status == 202);
    REQUIRE(f.music.wait_idle(std::chrono::seconds(5)));
    CHECK(f.call("POST", "/api/music/hilang/label").status == 404);
    CHECK(f.call("POST", "/api/music/suggestions").status == 202);
    REQUIRE(f.music.wait_idle(std::chrono::seconds(5)));
    {
        const std::scoped_lock lock(f.mutex);
        REQUIRE(f.music_tasks.size() == 3);
        CHECK(f.music_tasks[0].kind == "impor");
        CHECK(f.music_tasks[1].track == "ombak");
        CHECK(f.music_tasks[2].kind == "saran");
    }
    listed = ApiFixture::body(f.call("GET", "/api/music"));
    CHECK(listed["job"]["last_kind"] == "saran");
    CHECK(listed["job"]["last_message"] == "selesai");

    models::SongSearchList search;
    search.created_at = "2026-07-01T00:00:00Z";
    search.items.push_back({"haru", 60, 85, {"piano"}, {"emotional piano"}, {}, "Tanpa vokal."});
    REQUIRE(save_document(f.paths.music_dir() / "saran_lagu.json", search));
    CHECK(ApiFixture::body(f.call("GET", "/api/music"))["suggestions"]["items"][0]["mood"] == "haru");

    f.config_ok = false;
    CHECK(f.call("GET", "/api/music").status == 422);
    CHECK(f.call("PATCH", "/api/music/ombak", json{{"title", "x"}}.dump()).status == 422);
    f.config_ok = true;
    test::write_file(f.paths.music_library_file(), "{rusak");
    CHECK(f.call("GET", "/api/music").status == 400);
    CHECK(f.call("POST", "/api/music/ombak/label").status == 400);
}
