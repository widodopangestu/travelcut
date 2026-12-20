#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/AiFeedback.hpp"
#include "app/JobManager.hpp"
#include "app/Pipeline.hpp"
#include "app/Projects.hpp"
#include "app/ServerSecurity.hpp"
#include "core/Document.hpp"
#include "core/QrCode.hpp"
#include "core/TimeUtil.hpp"
#include "core/Yaml.hpp"
#include "services/LocalCa.hpp"
#include "services/Network.hpp"
#include "services/llm/ManualTasks.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
using nlohmann::json;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

// ---------------------------------------------------------------- token & access

TEST_CASE("the LAN token is random, private and kept until renewed", "[server][security]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    auto first = load_or_create_token(paths);
    REQUIRE(first);
    CHECK(first->size() == 64);
    CHECK(load_or_create_token(paths).value() == *first);
#if !defined(_WIN32)
    const auto perms = fs::status(paths.server_dir() / "token").permissions();
    CHECK((perms & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif
    auto renewed = load_or_create_token(paths, true);
    REQUIRE(renewed);
    CHECK(*renewed != *first);

    test::write_file(paths.server_dir() / "token", "rusak\n");  // broken file: a new token
    auto replaced = load_or_create_token(paths);
    REQUIRE(replaced);
    CHECK(replaced->size() == 64);
    CHECK(*replaced != "rusak");
}

TEST_CASE("token comparison", "[server][security]") {
    CHECK(token_equals("abc", "abc"));
    CHECK_FALSE(token_equals("abc", "abd"));
    CHECK_FALSE(token_equals("abc", "abcd"));
    CHECK_FALSE(token_equals("", ""));
}

TEST_CASE("access rules for local and LAN mode", "[server][security]") {
    const AccessPolicy local{false, ""};
    const AccessPolicy lan{true, std::string(64, 'a')};
    const std::string token(64, 'a');
    auto req = [](std::string path, std::string host) {
        RequestFacts r;
        r.method = "GET";
        r.path = std::move(path);
        r.host = std::move(host);
        return r;
    };

    SECTION("local mode only answers to localhost names (DNS rebinding)") {
        CHECK(decide_access(local, req("/api/projects", "localhost:8080")) == AccessDecision::Allow);
        CHECK(decide_access(local, req("/api/projects", "127.0.0.1:8080")) == AccessDecision::Allow);
        CHECK(decide_access(local, req("/api/projects", "[::1]:8080")) == AccessDecision::Allow);
        CHECK(decide_access(local, req("/api/projects", "LOCALHOST")) == AccessDecision::Allow);
        CHECK(decide_access(local, req("/api/projects", "evil.example:8080")) == AccessDecision::RejectHost);
        CHECK(decide_access(local, req("/", "192.168.1.5:8080")) == AccessDecision::RejectHost);
    }
    SECTION("requests from other websites are refused (CSRF, WebSocket hijacking)") {
        auto r = req("/api/projects", "localhost:8080");
        r.method = "POST";
        r.origin = "https://evil.example";
        CHECK(decide_access(local, r) == AccessDecision::RejectOrigin);
        r.origin = "http://localhost:8080";
        CHECK(decide_access(local, r) == AccessDecision::Allow);
        r.origin = "http://localhost:5173";  // frontend dev server
        CHECK(decide_access(local, r) == AccessDecision::Allow);
        r.origin = "null";
        CHECK(decide_access(local, r) == AccessDecision::RejectOrigin);
        r.method = "GET";
        CHECK(decide_access(local, r) == AccessDecision::Allow);
        auto ws = req("/ws", "192.168.1.5:8443");
        ws.origin = "https://evil.example";
        ws.authorization = "Bearer " + token;
        CHECK(decide_access(lan, ws) == AccessDecision::RejectOrigin);
        ws.origin = "https://192.168.1.5:8443";
        CHECK(decide_access(lan, ws) == AccessDecision::Allow);
        auto dev = req("/api/projects", "192.168.1.5:8443");
        dev.origin = "http://localhost:5173";  // only local mode trusts other localhost ports
        dev.authorization = "Bearer " + token;
        CHECK(decide_access(lan, dev) == AccessDecision::RejectOrigin);
    }
    SECTION("LAN mode needs the token for API, WebSocket and media") {
        for (const char* path : {"/api/projects", "/api", "/ws", "/media/trip/output/a.mp4"}) {
            auto r = req(path, "192.168.1.5:8443");
            CHECK(decide_access(lan, r) == AccessDecision::RejectToken);
            r.authorization = "Bearer " + token;
            CHECK(decide_access(lan, r) == AccessDecision::Allow);
            r.authorization = "Bearer " + std::string(64, 'b');
            CHECK(decide_access(lan, r) == AccessDecision::RejectToken);
            r.authorization.clear();
            r.cookie_token = token;
            CHECK(decide_access(lan, r) == AccessDecision::Allow);
            r.cookie_token.clear();
            r.query_token = token;
            CHECK(decide_access(lan, r) == AccessDecision::AllowAndSetCookie);
            r.query_token = "salah";
            CHECK(decide_access(lan, r) == AccessDecision::RejectToken);
        }
        CHECK(decide_access(lan, req("/", "192.168.1.5:8443")) == AccessDecision::Allow);
        CHECK(decide_access(lan, req("/ca.crt", "192.168.1.5:8443")) == AccessDecision::Allow);
        CHECK(decide_access(lan, req("/assets/app.js", "anything")) == AccessDecision::Allow);
        CHECK(decide_access(lan, req("/apiku", "x")) == AccessDecision::Allow);  // not under /api/
        const AccessPolicy no_token{true, ""};
        auto r = req("/api/projects", "x");
        r.authorization = "Bearer ";
        CHECK(decide_access(no_token, r) == AccessDecision::RejectToken);
    }
    CHECK_THAT(token_cookie("t"), ContainsSubstring("HttpOnly"));
    CHECK_THAT(token_cookie("t"), ContainsSubstring("Secure"));
    CHECK_THAT(token_cookie("t"), ContainsSubstring("SameSite=Strict"));
}

// ---------------------------------------------------------------- media

TEST_CASE("media paths never leave the project folder", "[server][security]") {
    test::StageFixture f;
    test::write_file(f.project_dir() / "output" / "video.mp4", "data");
    test::write_file(f.paths.root() / "config.yaml", "rahasia");
    test::write_file(f.project_dir() / ".lock", "");

    auto ok = resolve_media_path(f.paths, "/media/trip/output/video.mp4");
    REQUIRE(ok);
    CHECK(ok->filename() == "video.mp4");

    for (const char* bad :
         {"/media/trip/../config.yaml", "/media/trip/output/../../../config.yaml", "/media/../config.yaml",
          "/media/trip/./output/video.mp4", "/media/trip/output//video.mp4", "/media/trip/output\\..\\video.mp4",
          "/media/trip/.lock", "/media/trip/", "/media/trip", "/media/..%2fconfig.yaml", "/media/trip/output",
          "/media/trip/tidak-ada.mp4", "/media/Tr!p/x.mp4", "/media/trip/C:/Windows/win.ini", "/other/trip/x",
          "/media/trip//etc/passwd"}) {
        INFO(bad);
        auto r = resolve_media_path(f.paths, bad);
        REQUIRE_FALSE(r);
        CHECK(r.error().code == ErrorCode::NotFound);
    }
#if !defined(_WIN32)
    fs::create_symlink(f.paths.root() / "config.yaml", f.project_dir() / "output" / "link.mp4");
    CHECK_FALSE(resolve_media_path(f.paths, "/media/trip/output/link.mp4"));
    fs::create_directory_symlink(f.paths.root(), f.project_dir() / "luar");
    CHECK_FALSE(resolve_media_path(f.paths, "/media/trip/luar/config.yaml"));
#endif
}

TEST_CASE("music media stays inside music/library", "[server][security][music]") {
    test::StageFixture f;
    test::write_file(f.paths.music_library_dir() / "ombak.mp3", "mp3");
    test::write_file(f.paths.music_dir() / "music_library.json", "{}");
    test::write_file(f.paths.music_library_dir() / "sub" / "x.mp3", "mp3");
    auto ok = resolve_media_path(f.paths, "/media/_musik/ombak.mp3");
    REQUIRE(ok);
    CHECK(ok->filename() == "ombak.mp3");
    for (const char* bad : {"/media/_musik/../music_library.json", "/media/_musik/sub/x.mp3", "/media/_musik/",
                            "/media/_musik/tidak-ada.mp3", "/media/_lain/ombak.mp3"}) {
        INFO(bad);
        CHECK_FALSE(resolve_media_path(f.paths, bad));
    }
    CHECK(mime_type("a.flac") == "audio/flac");
    CHECK(mime_type("a.opus") == "audio/ogg");
    CHECK(mime_type("bukti.pdf") == "application/pdf");
}

TEST_CASE("byte ranges for video seeking", "[server]") {
    const auto range = [](std::string_view h, std::uint64_t size) { return parse_byte_range(h, size); };
    CHECK_FALSE(range("", 100).value());
    CHECK_FALSE(range("items=0-5", 100).value());
    CHECK_FALSE(range("bytes=0-5,10-20", 100).value());  // multiple: whole file
    CHECK_FALSE(range("bytes=abc", 100).value());
    CHECK_FALSE(range("bytes=a-5", 100).value());
    CHECK_FALSE(range("bytes=9-5", 100).value());
    CHECK_FALSE(range("bytes=-x", 100).value());
    auto first = range("bytes=0-99", 1000).value();
    REQUIRE(first);
    CHECK(first->offset == 0);
    CHECK(first->length == 100);
    auto open = range("bytes=900-", 1000).value();
    REQUIRE(open);
    CHECK(open->offset == 900);
    CHECK(open->length == 100);
    auto clamp = range("bytes=990-5000", 1000).value();
    REQUIRE(clamp);
    CHECK(clamp->length == 10);
    auto suffix = range("bytes=-50", 1000).value();
    REQUIRE(suffix);
    CHECK(suffix->offset == 950);
    CHECK(suffix->length == 50);
    auto big_suffix = range("bytes=-5000", 1000).value();
    REQUIRE(big_suffix);
    CHECK(big_suffix->offset == 0);
    CHECK(big_suffix->length == 1000);
    CHECK_FALSE(range("bytes=1000-", 1000));  // 416
    CHECK_FALSE(range("bytes=-0", 1000));
    CHECK_FALSE(range("bytes=-10", 0));
    CHECK(range("bytes=1000-", 1000).error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("content types", "[server]") {
    CHECK(mime_type("a/b.MP4") == "video/mp4");
    CHECK(mime_type("x.jpg") == "image/jpeg");
    CHECK(mime_type("index.html") == "text/html; charset=utf-8");
    CHECK(mime_type("travelcut-ca.crt") == "application/x-x509-ca-cert");
    CHECK(mime_type("x.unknown") == "application/octet-stream");
    // The PWA (mode Di Lokasi): browsers refuse a service worker or manifest with another type.
    CHECK(mime_type("sw.js") == "text/javascript");
    CHECK(mime_type("manifest.webmanifest") == "application/manifest+json");
    CHECK(mime_type("icons/icon-192.png") == "image/png");
    CHECK(mime_type("noext") == "application/octet-stream");
}

// ---------------------------------------------------------------- certificates & QR

TEST_CASE("local CA signs a server certificate for the LAN addresses", "[server][tls]") {
    test::TempDir dir;
    const std::vector<std::string> names = {"localhost", "127.0.0.1", "::1", "laptop", "192.168.1.20"};
    auto files = ensure_tls_files(dir.path(), names);
    REQUIRE(files);
    auto ca = read_certificate(files->ca_cert);
    REQUIRE(ca);
    CHECK(ca->is_ca);
    CHECK_THAT(ca->subject, ContainsSubstring("TravelCut CA lokal (laptop)"));
    CHECK(ca->sha256_fingerprint.size() == 95);  // 32 bytes "AB:..."
    auto server = read_certificate(files->cert);
    REQUIRE(server);
    CHECK_FALSE(server->is_ca);
    for (const char* n : {"localhost", "127.0.0.1", "laptop", "192.168.1.20", "0:0:0:0:0:0:0:1"}) {
        INFO(n);
        CHECK(std::ranges::find(server->names, n) != server->names.end());
    }
    CHECK(certificate_signed_by(files->cert, files->ca_cert).value());
    const auto expiry = timestamp_to_unix(server->not_after);
    const auto now = timestamp_to_unix(now_iso8601_utc());
    REQUIRE(expiry);
    CHECK(*expiry - *now > (kServerCertValidityDays - 1) * 86400LL);
    CHECK(*expiry - *now <= kServerCertValidityDays * 86400LL);
#if !defined(_WIN32)
    CHECK((fs::status(files->ca_key).permissions() & fs::perms::others_all) == fs::perms::none);
    CHECK((fs::status(files->key).permissions() & fs::perms::group_all) == fs::perms::none);
#endif

    // Same names: nothing changes. New LAN address: new server certificate, same CA.
    const auto ca_text = test::read_file(files->ca_cert);
    const auto cert_text = test::read_file(files->cert);
    REQUIRE(ensure_tls_files(dir.path(), names));
    CHECK(test::read_file(files->cert) == cert_text);
    auto moved = names;
    moved.back() = "10.0.0.7";
    REQUIRE(ensure_tls_files(dir.path(), moved));
    CHECK(test::read_file(files->cert) != cert_text);
    CHECK(test::read_file(files->ca_cert) == ca_text);
    CHECK(certificate_signed_by(files->cert, files->ca_cert).value());

    // A new CA (old one lost): the server certificate is made again for it.
    fs::remove(files->ca_key);
    REQUIRE(ensure_tls_files(dir.path(), moved));
    CHECK(test::read_file(files->ca_cert) != ca_text);
    CHECK(certificate_signed_by(files->cert, files->ca_cert).value());

    // Broken certificate file: replaced.
    test::write_file(files->cert, "rusak");
    REQUIRE(ensure_tls_files(dir.path(), moved));
    CHECK(certificate_signed_by(files->cert, files->ca_cert).value());
    CHECK_FALSE(read_certificate(dir.path() / "tidak-ada.crt"));
    test::write_file(dir.path() / "rusak.crt", "-----BEGIN CERTIFICATE-----\nxx\n");
    CHECK_FALSE(read_certificate(dir.path() / "rusak.crt"));
    CHECK_FALSE(certificate_signed_by(dir.path() / "rusak.crt", files->ca_cert));
    CHECK_FALSE(certificate_signed_by(files->cert, dir.path() / "rusak.crt"));
}

TEST_CASE("QR codes for the phone", "[server]") {
    auto svg = qr_svg("https://192.168.1.20:8080/ca.crt");
    REQUIRE(svg);
    CHECK(svg->starts_with("<svg"));
    CHECK_THAT(*svg, ContainsSubstring("<path d=\"M"));
    auto term = qr_terminal("https://192.168.1.20:8080/?token=abc");
    REQUIRE(term);
    CHECK(std::ranges::count(*term, '\n') > 10);
    CHECK_FALSE(qr_svg(std::string(5000, 'x')));
    CHECK_FALSE(qr_terminal(std::string(5000, 'x')));
}

TEST_CASE("network helpers", "[server]") {
    for (const auto& ip : lan_addresses()) {
        CHECK_FALSE(ip.starts_with("127."));
        CHECK(std::ranges::count(ip, '.') == 3);
    }
    CHECK_FALSE(host_name().empty());
    CHECK(port_free("127.0.0.1", 0));
}

TEST_CASE("settings are written back as YAML that reads the same", "[server][yaml]") {
    const json value = {{"server", {{"port", 8080}, {"lan", false}}},
                        {"text", "yes"},
                        {"number_text", "123"},
                        {"empty", ""},
                        {"list", {"a", "b"}},
                        {"nothing", nullptr},
                        {"ratio", 0.5}};
    const auto yaml = json_to_yaml(value);
    auto back = yaml_to_json(yaml, "uji");
    REQUIRE(back);
    CHECK(*back == value);
}

// ---------------------------------------------------------------- paste mode

TEST_CASE("JSON is found in a pasted Claude answer", "[server][manual]") {
    CHECK(extract_json("```json\n{\"a\": 1}\n```").value() == json{{"a", 1}});
    CHECK(extract_json("Ini jawabannya:\n```json\n{\"a\": [1, 2]}\n```\nSemoga membantu!").value() ==
          json{{"a", {1, 2}}});
    CHECK(extract_json("```\n[1,2]\n```").value() == json({1, 2}));
    CHECK(extract_json("Tentu! {\"judul\": \"Pantai {indah}\", \"x\": \"kutip \\\" }\"} selesai").value() ==
          json{{"judul", "Pantai {indah}"}, {"x", "kutip \" }"}});
    CHECK(extract_json("{rusak} lalu {\"ok\": true}").value() == json{{"ok", true}});
    CHECK(extract_json("```json\n{rusak\n```\n{\"b\": 2}").value() == json{{"b", 2}});
    CHECK(extract_json("{\"a\": 1").error().code == ErrorCode::Parse);
    CHECK(extract_json("tidak ada json").error().code == ErrorCode::Parse);
    CHECK(extract_json("```json\n{\"a\":1}").value() == json{{"a", 1}});  // unterminated fence: still found
    CHECK_FALSE(extract_json("] {"));
}

TEST_CASE("paste mode tasks: list, prompt, answer, skip", "[server][manual]") {
    test::StageFixture f;
    const auto dir = f.project_dir() / "manual";
    test::write_file(dir / "story_plan.prompt.md", "# Tugas\nBuat rencana.");
    test::write_file(dir / "story_plan.schema.json",
                     R"({"type":"object","required":["sections"],"properties":{"sections":{"type":"array"}}})");
    test::write_file(dir / "youtube_metadata.prompt.md", "# Metadata");
    test::write_file(dir / "Bad-Name.prompt.md", "x");
    test::write_file(dir / "catatan.txt", "x");

    auto tasks = list_manual_tasks(f.paths, f.project);
    REQUIRE(tasks.size() == 2);
    CHECK(tasks[0].task == "story_plan");
    CHECK(tasks[0].state == ManualTaskState::Waiting);
    CHECK(to_json(tasks[0])["status"] == "menunggu");
    CHECK(manual_prompt(f.paths, f.project, "story_plan").value() == "# Tugas\nBuat rencana.");
    CHECK(manual_prompt(f.paths, f.project, "tidak_ada").error().code == ErrorCode::NotFound);
    CHECK(manual_prompt(f.paths, f.project, "../x").error().code == ErrorCode::InvalidArgument);

    auto wrong = save_manual_answer(f.paths, f.project, "story_plan", "```json\n{\"bagian\": []}\n```");
    REQUIRE_FALSE(wrong);
    CHECK(wrong.error().code == ErrorCode::Validation);
    CHECK_THAT(wrong.error().message, ContainsSubstring("belum sesuai format"));
    CHECK_THAT(wrong.error().detail, ContainsSubstring("sections"));
    CHECK_FALSE(fs::exists(dir / "story_plan.answer.json"));
    CHECK(save_manual_answer(f.paths, f.project, "story_plan", "tanpa json").error().code == ErrorCode::Parse);
    CHECK(save_manual_answer(f.paths, f.project, "lain", "{}").error().code == ErrorCode::NotFound);
    CHECK(save_manual_answer(f.paths, f.project, "A", "{}").error().code == ErrorCode::InvalidArgument);

    REQUIRE(skip_manual_task(f.paths, f.project, "story_plan"));
    CHECK(list_manual_tasks(f.paths, f.project)[0].state == ManualTaskState::Skipped);
    auto ok = save_manual_answer(f.paths, f.project, "story_plan", "Berikut:\n```json\n{\"sections\": []}\n```");
    REQUIRE(ok);
    CHECK(*ok == json{{"sections", json::array()}});
    CHECK_FALSE(fs::exists(dir / "story_plan.skipped"));  // answered after all
    tasks = list_manual_tasks(f.paths, f.project);
    CHECK(tasks[0].state == ManualTaskState::Answered);
    CHECK(to_json(tasks[0])["status"] == "terjawab");
    CHECK_FALSE(tasks[0].updated_at.empty());
    CHECK(skip_manual_task(f.paths, f.project, "tidak_ada").error().code == ErrorCode::NotFound);
    CHECK(skip_manual_task(f.paths, f.project, "").error().code == ErrorCode::InvalidArgument);

    // Without a schema file any JSON is accepted; a broken schema is reported.
    REQUIRE(save_manual_answer(f.paths, f.project, "youtube_metadata", "{\"titles\": [\"A\"]}"));
    test::write_file(dir / "youtube_metadata.schema.json", "{rusak");
    CHECK(save_manual_answer(f.paths, f.project, "youtube_metadata", "{}").error().code == ErrorCode::Parse);
    CHECK(list_manual_tasks(f.paths, "tidak-ada").empty());
}

// ---------------------------------------------------------------- AI feedback

TEST_CASE("feedback, few-shot examples and eval history", "[server][ai]") {
    test::StageFixture f;
    const auto names = prompt_names();
    CHECK(std::ranges::find(names, "youtube_metadata") != names.end());
    CHECK(std::ranges::find(names, "plan_story") != names.end());

    models::FeedbackEntry entry;
    entry.target = "judul";
    entry.rating = models::FeedbackRating::Dislike;
    entry.note = "Terlalu panjang";
    auto added = add_feedback(f.paths, f.project, entry);
    REQUIRE(added);
    CHECK(added->id.starts_with("fb-"));
    CHECK_FALSE(added->created_at.empty());
    REQUIRE(add_feedback(f.paths, f.project, entry));
    CHECK(load_feedback(f.paths, f.project).value().items.size() == 2);
    entry.note = std::string(2001, 'x');
    CHECK(add_feedback(f.paths, f.project, entry).error().code == ErrorCode::InvalidArgument);
    CHECK(load_feedback(f.paths, "tidak-ada").error().code == ErrorCode::NotFound);

    CHECK(load_fewshot(f.paths, "youtube_metadata").value().examples.empty());
    CHECK(load_fewshot(f.paths, "tidak_ada").error().code == ErrorCode::NotFound);
    models::FewShotExample ex;
    ex.output = json{{"titles", {"Pantai Contoh"}}};
    std::vector<std::string> ids;
    for (int i = 0; i < 3; ++i) {
        auto e = add_fewshot(f.paths, "youtube_metadata", ex);
        REQUIRE(e);
        ids.push_back(e->id);
    }
    auto full = add_fewshot(f.paths, "youtube_metadata", ex);
    REQUIRE_FALSE(full);
    CHECK(full.error().code == ErrorCode::Conflict);
    CHECK_THAT(full.error().message, ContainsSubstring("Hapus satu contoh"));
    REQUIRE(remove_fewshot(f.paths, "youtube_metadata", ids[1]));
    CHECK(load_fewshot(f.paths, "youtube_metadata").value().examples.size() == 2);
    CHECK(remove_fewshot(f.paths, "youtube_metadata", "ex-x").error().code == ErrorCode::NotFound);
    ex.output = "teks";
    CHECK(add_fewshot(f.paths, "youtube_metadata", ex).error().code == ErrorCode::InvalidArgument);
    ex.output = json::object();
    ex.note = std::string(2001, 'x');
    CHECK(add_fewshot(f.paths, "youtube_metadata", ex).error().code == ErrorCode::InvalidArgument);

    CHECK(load_eval_history(f.paths).value().runs.empty());
    models::EvalHistory history;
    history.runs.push_back({"run-1", "2026-12-18T10:00:00Z", "plan_story", 3, "ollama", "qwen2.5:14b", 80.0, {}});
    REQUIRE(save_document(f.paths.eval_history_file(), history));
    CHECK(load_eval_history(f.paths).value().runs.size() == 1);
}

// ---------------------------------------------------------------- projects

TEST_CASE("projects: list, status, trash and restore", "[server][projects]") {
    test::StageFixture f;
    NewProjectOptions other;
    other.id = "kedua";
    other.input_dirs = {f.footage};
    REQUIRE(create_project(f.paths, other));
    fs::create_directories(f.paths.work_dir() / "bukan-proyek");
    fs::create_directories(f.paths.work_dir() / ".tersembunyi");
    auto list = list_projects(f.paths);
    REQUIRE(list.size() == 2);

    CHECK(parse_project_status("diedit").value() == models::ProjectStatus::Edited);
    CHECK(parse_project_status("selesai").error().code == ErrorCode::InvalidArgument);
    auto edited = change_project_status(f.paths, f.project, models::ProjectStatus::Edited);
    REQUIRE(edited);
    CHECK(edited->status == models::ProjectStatus::Edited);
    auto ready = change_project_status(f.paths, f.project, models::ProjectStatus::ReadyToUpload);
    REQUIRE_FALSE(ready);
    CHECK_THAT(ready.error().message, ContainsSubstring("travelcut check trip"));
    auto published = change_project_status(f.paths, f.project, models::ProjectStatus::Published);
    REQUIRE(published);
    CHECK(published->upload_date.has_value());
    CHECK_FALSE(change_project_status(f.paths, "tidak-ada", models::ProjectStatus::Edited));

    {
        auto lock = lock_project(f.paths, "kedua");
        REQUIRE(lock);
        auto busy = trash_project(f.paths, "kedua");
        REQUIRE_FALSE(busy);
        CHECK(busy.error().code == ErrorCode::Conflict);
        CHECK_THAT(busy.error().message, ContainsSubstring("sedang diproses"));
    }
    auto entry = trash_project(f.paths, "kedua");
    REQUIRE(entry);
    CHECK(entry->project == "kedua");
    CHECK_FALSE(fs::exists(f.paths.project_dir("kedua")));
    CHECK(fs::exists(f.footage));  // footage untouched
    CHECK(list_projects(f.paths).size() == 1);
    CHECK(trash_project(f.paths, "kedua").error().code == ErrorCode::NotFound);
    CHECK(trash_project(f.paths, "../x").error().code == ErrorCode::InvalidArgument);

    auto trash = list_trash(f.paths);
    REQUIRE(trash.size() == 1);
    CHECK(trash[0].deleted_at == entry->deleted_at);
    CHECK(restore_project(f.paths, "tidak-ada").error().code == ErrorCode::NotFound);
    REQUIRE(create_project(f.paths, other));  // same id again
    CHECK(restore_project(f.paths, entry->entry).error().code == ErrorCode::Conflict);
    REQUIRE(trash_project(f.paths, "kedua"));
    auto restored = restore_project(f.paths, entry->entry);
    REQUIRE(restored);
    CHECK(restored->id == "kedua");
    CHECK(list_trash(f.paths).size() == 1);
}

// ---------------------------------------------------------------- jobs

namespace {

struct JobsFixture : test::StageFixture {
    std::mutex mutex;
    std::vector<JobEvent> events;
    std::atomic<int> runs{0};
    std::function<Result<void>(const models::Job&, const ProgressCallback&, const std::stop_token&)> behaviour =
        [](const models::Job&, const ProgressCallback& report, const std::stop_token&) -> Result<void> {
        report({"ingest", 50.0, "Setengah"});
        return {};
    };

    std::unique_ptr<JobManager> make() {
        auto jobs = std::make_unique<JobManager>(
            paths, [this](const models::Job& j, const ProgressCallback& p, const std::stop_token& s) {
                ++runs;
                return behaviour(j, p, s);
            });
        jobs->set_listener([this](const JobEvent& e) {
            const std::scoped_lock lock(mutex);
            events.push_back(e);
        });
        return jobs;
    }

    models::Job request(const std::string& stage = "ingest") {
        models::Job j;
        j.project = project;
        j.stage = stage;
        return j;
    }
};

}  // namespace

TEST_CASE("jobs run one at a time and are saved in jobs.json", "[server][jobs]") {
    JobsFixture f;
    auto jobs = f.make();
    jobs->start();
    auto job = jobs->submit(f.request());
    REQUIRE(job);
    CHECK(job->status == models::JobStatus::Queued);
    CHECK(job->id.starts_with("job-"));
    REQUIRE(jobs->wait_idle(5s));
    auto done = jobs->find(job->id);
    REQUIRE(done);
    CHECK(done->status == models::JobStatus::Done);
    CHECK(done->percent == 100.0);
    CHECK(done->current_stage == "ingest");
    CHECK(done->started_at.has_value());
    CHECK(done->finished_at.has_value());
    CHECK_FALSE(jobs->active_for(f.project));
    CHECK(jobs->list(f.project).size() == 1);
    CHECK(jobs->list(std::string("lain")).empty());
    CHECK_FALSE(jobs->find("job-x"));

    auto saved = load_document<models::JobList>(f.project_dir() / "jobs.json");
    REQUIRE(saved);
    REQUIRE(saved->jobs.size() == 1);
    CHECK(saved->jobs[0].status == models::JobStatus::Done);

    const std::scoped_lock lock(f.mutex);
    REQUIRE(f.events.size() >= 3);
    CHECK(f.events.front().type == "job");  // queued
    CHECK(f.events.front().job.status == models::JobStatus::Queued);
    const auto progress = std::ranges::find(f.events, std::string("progress"), &JobEvent::type);
    REQUIRE(progress != f.events.end());
    const auto ws = progress->to_json();
    CHECK(ws["type"] == "progress");
    CHECK(ws["project"] == "trip");
    CHECK(ws["job_id"] == job->id);
    CHECK(ws["stage"] == "ingest");
    CHECK(ws["percent"] == 50.0);
    CHECK(ws["message"] == "Setengah");
    CHECK(ws["status"] == "berjalan");
    CHECK_FALSE(ws["timestamp"].get<std::string>().empty());
    CHECK(f.events.back().job.status == models::JobStatus::Done);
}

TEST_CASE("one active job per project; cancel queued and running jobs", "[server][jobs]") {
    JobsFixture f;
    NewProjectOptions other;
    other.id = "kedua";
    other.input_dirs = {f.footage};
    REQUIRE(create_project(f.paths, other));
    std::atomic<bool> started{false};
    f.behaviour = [&started](const models::Job&, const ProgressCallback& progress,
                             const std::stop_token& stop) -> Result<void> {
        started = true;
        while (!stop.stop_requested()) {
            progress({"render", 10.0, "Merender"});
            std::this_thread::sleep_for(10ms);
        }
        return make_error(ErrorCode::Cancelled, "Dibatalkan.");
    };
    auto jobs = f.make();
    jobs->start();
    auto running = jobs->submit(f.request("render"));
    REQUIRE(running);
    auto twice = jobs->submit(f.request("plan"));
    REQUIRE_FALSE(twice);
    CHECK(twice.error().code == ErrorCode::Conflict);
    CHECK_THAT(twice.error().message, ContainsSubstring("sedang menjalankan render"));

    auto second = f.request("ingest");
    second.project = "kedua";
    auto queued = jobs->submit(second);  // another project: waits for the worker
    REQUIRE(queued);
    while (!started) {
        std::this_thread::sleep_for(5ms);
    }
    CHECK(jobs->active_for("kedua")->status == models::JobStatus::Queued);
    auto cancelled = jobs->cancel(queued->id);
    REQUIRE(cancelled);
    CHECK(cancelled->status == models::JobStatus::Cancelled);
    CHECK(jobs->cancel(queued->id).error().code == ErrorCode::Conflict);
    CHECK(jobs->cancel("job-x").error().code == ErrorCode::NotFound);

    auto stopping = jobs->cancel(running->id);
    REQUIRE(stopping);
    CHECK(stopping->message == "Membatalkan…");
    REQUIRE(jobs->wait_idle(5s));
    CHECK(jobs->find(running->id)->status == models::JobStatus::Cancelled);
    CHECK(f.runs == 1);  // the cancelled queued job never ran
}

TEST_CASE("failed jobs keep the message and the detail", "[server][jobs]") {
    JobsFixture f;
    f.behaviour = [](const models::Job&, const ProgressCallback&, const std::stop_token&) -> Result<void> {
        return make_error(ErrorCode::Process, "FFmpeg gagal. Periksa file klip.", "exit 1");
    };
    auto jobs = f.make();
    jobs->start();
    auto job = jobs->submit(f.request());
    REQUIRE(job);
    REQUIRE(jobs->wait_idle(5s));
    auto failed = jobs->find(job->id);
    CHECK(failed->status == models::JobStatus::Failed);
    CHECK(failed->message == "FFmpeg gagal. Periksa file klip.");
    CHECK(failed->error_detail == "exit 1");

    f.behaviour = [](const models::Job&, const ProgressCallback&, const std::stop_token&) -> Result<void> {
        throw std::runtime_error("boom");
    };
    auto thrown = jobs->submit(f.request());
    REQUIRE(thrown);
    REQUIRE(jobs->wait_idle(5s));
    CHECK(jobs->find(thrown->id)->status == models::JobStatus::Failed);
    CHECK(jobs->find(thrown->id)->error_detail == "boom");
}

TEST_CASE("jobs resume after a restart", "[server][jobs]") {
    JobsFixture f;
    models::JobList list;
    models::Job interrupted;
    interrupted.id = "job-lama-1";
    interrupted.project = f.project;
    interrupted.stage = "render";
    interrupted.status = models::JobStatus::Running;
    interrupted.created_at = "2026-12-18T10:00:00Z";
    interrupted.percent = 40.0;
    models::Job finished = interrupted;
    finished.id = "job-lama-0";
    finished.status = models::JobStatus::Done;
    finished.created_at = "2026-12-18T09:00:00Z";
    list.jobs = {finished, interrupted};
    REQUIRE(save_document(f.project_dir() / "jobs.json", list));
    test::write_file(f.paths.work_dir() / "rusak" / "jobs.json", "{");  // ignored with a warning

    std::vector<std::string> ran;
    f.behaviour = [&ran](const models::Job& j, const ProgressCallback&, const std::stop_token&) -> Result<void> {
        ran.push_back(j.id);
        return {};
    };
    auto jobs = f.make();
    jobs->start();
    REQUIRE(jobs->wait_idle(5s));
    CHECK(ran == std::vector<std::string>{"job-lama-1"});
    CHECK(jobs->find("job-lama-1")->status == models::JobStatus::Done);
    CHECK(jobs->find("job-lama-0")->status == models::JobStatus::Done);
}

TEST_CASE("stopping the server puts the running job back in the queue", "[server][jobs]") {
    JobsFixture f;
    std::atomic<bool> started{false};
    f.behaviour = [&started](const models::Job&, const ProgressCallback&, const std::stop_token& stop) -> Result<void> {
        started = true;
        while (!stop.stop_requested()) {
            std::this_thread::sleep_for(5ms);
        }
        return make_error(ErrorCode::Cancelled, "Dibatalkan.");
    };
    std::string id;
    {
        auto jobs = f.make();
        jobs->start();
        id = jobs->submit(f.request("render"))->id;
        while (!started) {
            std::this_thread::sleep_for(5ms);
        }
    }  // destructor = server shutdown
    auto saved = load_document<models::JobList>(f.project_dir() / "jobs.json");
    REQUIRE(saved);
    CHECK(saved->jobs[0].status == models::JobStatus::Queued);
    CHECK_THAT(saved->jobs[0].message, ContainsSubstring("dilanjutkan saat server jalan lagi"));

    f.behaviour = [](const models::Job&, const ProgressCallback&, const std::stop_token&) -> Result<void> {
        return {};
    };
    auto jobs = f.make();
    jobs->start();
    REQUIRE(jobs->wait_idle(5s));
    CHECK(jobs->find(id)->status == models::JobStatus::Done);
}

TEST_CASE("only the newest finished jobs are kept", "[server][jobs]") {
    JobsFixture f;
    auto jobs = f.make();
    jobs->start();
    for (std::size_t i = 0; i < kKeptFinishedJobs + 3; ++i) {
        REQUIRE(jobs->submit(f.request()));
        REQUIRE(jobs->wait_idle(5s));
    }
    CHECK(jobs->list(f.project).size() == kKeptFinishedJobs);
}

TEST_CASE("stage status for the project page", "[server]") {
    test::StageFixture f;
    const auto states = stage_states(f.paths, f.config, f.project, {});
    REQUIRE(states.size() == pipeline_stage_names().size());
    CHECK(states.front().name == "ingest");
    CHECK_FALSE(states.front().done);
    CHECK(stage_states(f.paths, f.config, "tidak-ada", {}).empty());
}

// Regression (Fase 7B): a restarted server ran beside the old one that was still stopping a
// transcription; both wrote jobs.json and the recovered job failed on the project lock.
TEST_CASE("only one server per data folder; it waits for the previous one", "[server]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    auto first = acquire_server_lock(paths, std::chrono::milliseconds(0));
    REQUIRE(first.has_value());
    int waited = 0;
    auto second = acquire_server_lock(paths, std::chrono::milliseconds(300), [&] { ++waited; });
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error().code == ErrorCode::Conflict);
    CHECK_THAT(second.error().message, ContainsSubstring("sudah berjalan"));
    CHECK(waited == 1);

    std::jthread release([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        *first = FileLock{};
    });
    auto third = acquire_server_lock(paths, std::chrono::seconds(5));
    CHECK(third.has_value());
}

TEST_CASE("server jobs wait for a project that another program is processing", "[server]") {
    test::TempDir dir;
    const Paths paths(dir.path());
    std::filesystem::create_directories(paths.project_dir("sibuk"));
    auto cli = lock_project(paths, "sibuk");
    REQUIRE(cli.has_value());
    CHECK(lock_project(paths, "sibuk").error().code == ErrorCode::Conflict);

    std::vector<std::string> messages;
    std::jthread release([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        *cli = FileLock{};
    });
    auto waited = wait_project_lock(paths, "sibuk", [&](const StageProgress& p) { messages.push_back(p.message); }, {});
    CHECK(waited.has_value());
    REQUIRE(messages.size() == 1);
    CHECK_THAT(messages[0], ContainsSubstring("Menunggu program TravelCut lain"));

    // Cancelling while waiting.
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = wait_project_lock(paths, "sibuk", {}, stop.get_token());
    CHECK_FALSE(cancelled.has_value());
    CHECK(cancelled.error().code == ErrorCode::Cancelled);
}
