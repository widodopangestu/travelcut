// Every data model: JSON round trip, schema validity, and schema rejection of bad examples.

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/Models.hpp"
#include "core/Schema.hpp"

using namespace tc::models;
using nlohmann::json;

namespace {

GeneratedBy gen() {
    return {"ollama", "qwen2.5:7b", "plan_story", 3};
}

// A fully populated example of each document (all optional fields set).
Project sample(Project* /*tag*/) {
    Project p;
    p.id = "pantai-contoh-2026";
    p.name = "Pantai Contoh";
    p.input_dirs = {"/footage/hp", "/footage/actioncam"};
    p.extra_formats = {"shorts"};
    p.theme = Theme::Beach;
    p.trip_type = TripType::Casual;
    p.status = ProjectStatus::ReadyToUpload;
    p.trip_start = "2026-12-05";
    p.trip_end = "2026-12-06";
    p.upload_date = "2026-12-19";
    p.created_at = "2026-12-01T08:00:00Z";
    p.camera_offsets_s = {{"actioncam", -3600.5}};
    return p;
}
Brief sample(Brief* /*tag*/) {
    Brief b;
    b.destination = "Pantai Contoh";
    b.location_id = "pantai-contoh";
    b.start_date = "2026-12-05";
    b.days = 2;
    b.members = {{"Budi", "Ayah", 38}, {"Sari", "Kakak", 9}};
    b.activities = {"main pasir"};
    b.equipment = {"HP", "action cam"};
    b.location_notes = "Tiket Rp10.000 menurut catatan pengguna";
    b.subtypes = {"pasir_putih"};
    b.utc_offset_h = 8.0;
    return b;
}
ShotList sample(ShotList* /*tag*/) {
    ShotList s;
    s.template_id = "pantai";
    ShotItem item;
    item.id = "s1";
    item.story_section = "hook";
    item.category = ShotCategory::Reaction;
    item.priority = ShotPriority::Required;
    item.orientation = Orientation::Any;
    item.description = "Anak lari ke ombak";
    item.tips = "Rekam dari depan, posisi rendah";
    item.status = ShotStatus::Retake;
    item.matched_clips = {"c1"};
    item.checked = true;
    item.checked_at = "2026-12-05T08:00:00Z";
    item.note = "ombak besar";
    item.updated_at = "2026-12-05T08:00:00Z";
    item.template_item = "lari_ke_ombak";
    item.match_reason = "IMG_0001.MOV 0:10–0:14: goyang berat";
    s.items = {item};
    s.subtypes = {"pasir_putih"};
    s.revision = 3;
    s.updated_at = "2026-12-05T08:00:00Z";
    s.brief_hash = "abc";
    s.tech_tips = {"Pasang penutup bulu di mic."};
    s.safety = {"Anak dalam jangkauan tangan."};
    s.warnings = {"Trip santai"};
    s.generated_by = gen();
    s.location_name = "Pantai Contoh";
    s.sun = {{1, "2026-07-10", "06:04", "17:51", "05:41–06:28", "17:27–18:14", "05:30–05:41", "18:14–18:25"}};
    return s;
}
ClipList sample(ClipList* /*tag*/) {
    Clip c;
    c.id = "c1";
    c.source_path = "/footage/hp/IMG_0001.MOV";
    c.device = "iPhone 13";
    c.recorded_at = "2026-12-05T07:30:00+07:00";
    c.recorded_at_corrected = "2026-12-05T07:30:00+07:00";
    c.duration_s = 12.5;
    c.width = 1920;
    c.height = 1080;
    c.fps = 29.97;
    c.rotation = 90;
    c.has_audio = true;
    c.video_codec = "hevc";
    c.gps = GpsPoint{-6.9, 106.3};
    c.proxy_path = "proxy/c1.mp4";
    c.size_bytes = 123456789;
    return ClipList{1, {c}, {{"/footage/rusak.mov", "File rusak"}}};
}
Transcript sample(Transcript* /*tag*/) {
    Transcript t;
    t.model = "ggml-large-v3-turbo-q5_0.bin";
    t.clips = {{"c1", {{0.0, 1.5, "Halo semua", {{0.0, 0.6, "Halo", 0.98}, {0.7, 1.5, "semua", 0.91}}}}}};
    return t;
}
SceneList sample(SceneList* /*tag*/) {
    Scene s;
    s.id = "c1-s1";
    s.clip_id = "c1";
    s.start_s = 0.0;
    s.end_s = 4.2;
    s.keyframes = {{1.0, "keyframes/c1-s1-1.jpg"}};
    s.description = "Pantai berpasir putih";
    s.category = ShotCategory::Establishing;
    s.scores = SceneScores{8.0, 2.0, 5.5};
    s.issues = {{IssueType::Wind, IssueSeverity::Major, 0.7, "angin kencang"}};
    s.starred = true;
    return SceneList{1, {s}, gen()};
}
GapReport sample(GapReport* /*tag*/) {
    GapReport g;
    g.created_at = "2026-12-05T20:00:00Z";
    g.fulfilled = {"s1"};
    g.retake = {{"s2", "goyang"}};
    g.missing = {"s3"};
    g.imbalance = {"terlalu banyak establishing"};
    g.suggestions = {"Rekam reaksi anak saat sarapan"};
    g.shotlist_revision = 3;
    g.days_with_footage = {1, 2};
    g.next_day = 3;
    g.summary = "Shot wajib terpenuhi 1 dari 2";
    g.upcoming = {"s4"};
    g.checked_not_found = {"s3"};
    g.stats = {{"reaksi", {2, 12.5}}};
    g.generated_by = gen();
    return g;
}
EditPlan sample(EditPlan* /*tag*/) {
    EditPlan e;
    e.format = "panduan_keluarga";
    e.target_duration_s = 720;
    Segment seg{"seg1", SegmentKind::Clip, "c1", 1.0, 5.0, "momen terbaik", std::string("Pantai Contoh"), std::nullopt};
    Segment narration{"seg2", SegmentKind::Narration, "c1", 6.0, 14.0, "intro", std::nullopt, std::string("intro-1")};
    e.sections = {{"hook", "Hook", "Pembuka", "pantai_ceria", {seg, narration}}};
    e.generated_by = gen();
    e.title = "Reaksi anak pertama kali lihat laut";
    return e;
}
MusicPlan sample(MusicPlan* /*tag*/) {
    return MusicPlan{1, "panduan_keluarga", "abc123", {{"hook", "track-01", 2.0, -16.0, -12.0}}, {"peringatan"}};
}
MusicLibrary sample(MusicLibrary* /*tag*/) {
    MusicTrack t;
    t.id = "track-01";
    t.file = "track-01.mp3";
    t.title = "Lagu Ceria";
    t.artist = "Artis Contoh";
    t.moods = {"pantai_ceria", "hangat_keluarga"};
    t.story_parts = {"pembuka"};
    t.mood_reason = "Tempo 120 BPM dan energi tinggi.";
    t.moods_by = TagOrigin::Ai;
    t.tagged_by = gen();
    t.bpm = 120.0;
    t.duration_s = 95.0;
    t.vocal = false;
    t.analysis = MusicAnalysis{120.0, 0.8, 0.7, 0.2, -14.1, -1.2, 0.05, 0.4, 93.5, {0.1, 0.9, 0.5}};
    t.source = MusicSource::Other;
    t.source_name = "Contoh Audio Library";
    t.license = "CC BY 4.0";
    t.source_url = "https://contoh.example/lagu-ceria";
    t.proof_file = "track-01.lisensi.png";
    t.credit = "Lagu Ceria oleh Artis Contoh (CC BY 4.0)";
    t.sha256 = "ab12";
    t.added_at = "2026-07-01T08:00:00Z";
    return MusicLibrary{2, {t}};
}
SongSearchList sample(SongSearchList* /*tag*/) {
    SongSearchList l;
    l.created_at = "2026-07-01T08:00:00Z";
    l.made_by = TagOrigin::Ai;
    l.generated_by = gen();
    l.items = {{"haru", 60, 85, {"piano"}, {"emotional piano"}, {MusicSource::YoutubeAudioLibrary}, "Tanpa vokal."}};
    return l;
}
MusicHistory sample(MusicHistory* /*tag*/) {
    return MusicHistory{1, {{"pantai-juli", "panduan_keluarga", "track-01", "2026-07-20T10:00:00Z"}}};
}
ThumbnailSet sample(ThumbnailSet* /*tag*/) {
    ThumbnailSet t;
    t.format = "panduan_keluarga";
    t.plan_hash = "abc";
    t.items = {
        {"output/p.panduan_keluarga.thumb-1.jpg", "a", 12.5, "Pantai Rahasia!", "kiri_bawah", Box{56, 400, 700, 260}}};
    t.warnings = {"x"};
    t.generated_by = gen();
    t.brand = BrandUse{"Nunito/Nunito-Bold.ttf", true};
    return t;
}
RenderInfo sample(RenderInfo* /*tag*/) {
    RenderInfo r;
    r.format = "panduan_keluarga";
    r.output = "output/pantai-juli.panduan_keluarga.mp4";
    r.subtitles = "output/pantai-juli.panduan_keluarga.srt";
    r.duration_s = 61.5;
    r.width = 1920;
    r.height = 1080;
    r.fps = 30.0;
    r.encoder = "libx264";
    r.plan_hash = "def";
    r.end_screen_s = 20.0;
    r.overlays = {{"teks_lokasi", "Pantai Contohsari", 2.5, 6.5, 115, 870, 600, 60, 1}};
    r.input_hash = "abc";
    r.rendered_at = "2026-07-21T10:00:00Z";
    r.sections = {{"hook", "Pembuka", 0.0, 5.0}};
    r.segments = {{"hook-1", "a", 0.0, 5.0}};
    r.loudness = Loudness{-14.0, -1.6, 5.0};
    r.warnings = {"tanpa musik"};
    return r;
}
YoutubeMetadata sample(YoutubeMetadata* /*tag*/) {
    YoutubeMetadata y;
    y.titles = {"Pantai Contoh Dekat Kota", "Judul 2", "Judul 3"};
    y.description = "Deskripsi";
    y.tags = {"pantai", "liburan keluarga"};
    y.chapters = {{0, "Pembuka"}, {30, "Perjalanan"}, {90, "Pantai"}};
    y.music_credits = "Musik: Contoh (CC-BY)";
    y.format = "panduan_keluarga";
    y.plan_hash = "abc";
    y.warnings = {"peringatan"};
    y.generated_by = gen();
    return y;
}
QualityReport sample(QualityReport* /*tag*/) {
    QualityReport q;
    q.created_at = "2026-12-10T10:00:00Z";
    q.render_path = "output/final.mp4";
    q.format = "panduan_keluarga";
    q.rendered_at = "2026-12-10T09:00:00Z";
    q.findings = {{"loudness", FindingLevel::Red, "Terlalu pelan", 12.0, std::string("hook"), "Render ulang"},
                  {"blur_regions", FindingLevel::NotApplicable, "Belum berlaku", std::nullopt, std::nullopt, ""}};
    return q;
}
BackupStatus sample(BackupStatus* /*tag*/) {
    BackupFile f{"hp/IMG_0001.MOV", 1000, std::string(64, 'a')};
    return BackupStatus{1, {{"/mnt/hdd/backup", "2026-12-05T21:00:00Z", "2026-12-05T21:10:00Z", {f}}}};
}
WorkLog sample(WorkLog* /*tag*/) {
    return WorkLog{1,
                   {{"ingest", "2026-12-05T21:00:00Z", 321.5, RunStatus::Cancelled}},
                   {{"rencana_edit", 30, "2026-12-07", "pangkas hook", std::nullopt},
                    {"klip_scene", 12.5, "2026-12-08", "", WorkSource::Auto}}};
}
Costs sample(Costs* /*tag*/) {
    Costs c;
    c.items = {{CostCategory::Ticket, "Tiket masuk", 40000, 4},
               {CostCategory::Food, "Makan siang", 150000, std::nullopt}};
    c.people = 4;
    c.note = "Harga Juli 2026";
    c.updated_at = "2026-12-19T08:00:00Z";
    return c;
}
KidsRating sample(KidsRating* /*tag*/) {
    KidsRating r;
    r.kids = {{"Kakak", 9, {5, 4, 5, 2}, "Ombaknya kayak ngajak main!"}, {"Adik", std::nullopt, {4, 5, 3, 4}, ""}};
    r.updated_at = "2026-12-19T08:00:00Z";
    return r;
}
JobList sample(JobList* /*tag*/) {
    Job j;
    j.id = "job-1";
    j.project = "pantai-contoh-2026";
    j.stage = "ingest";
    j.status = JobStatus::Running;
    j.created_at = "2026-12-05T21:00:00Z";
    j.started_at = "2026-12-05T21:00:01Z";
    j.percent = 42.5;
    j.message = "Membuat proxy 3/10";
    j.current_stage = "ingest";
    j.format = "panduan_keluarga";
    Job backup;
    backup.id = "job-2";
    backup.project = "pantai-contoh-2026";
    backup.stage = "backup";
    backup.status = JobStatus::Failed;
    backup.created_at = "2026-12-05T21:10:00Z";
    backup.target = "/media/disk/cadangan";
    backup.verify = true;
    backup.error_detail = "disk penuh";
    return JobList{1, {j, backup}};
}
FeedbackList sample(FeedbackList* /*tag*/) {
    return FeedbackList{1,
                        {{"fb-1", "judul", FeedbackRating::Dislike, "Terlalu panjang", "2026-12-05T21:00:00Z",
                          "panduan_keluarga", "3", "qwen2.5:14b"}}};
}
FewShotSet sample(FewShotSet* /*tag*/) {
    return FewShotSet{1,
                      "youtube_metadata",
                      {{"ex-1", "2026-12-05T21:00:00Z", "pantai-contoh-2026", "Judul favorit",
                        json{{"titles", json::array({"Pantai Contoh"})}}}}};
}
EvalHistory sample(EvalHistory* /*tag*/) {
    return EvalHistory{1,
                       {{"run-1",
                         "2026-12-05T21:00:00Z",
                         "story_plan",
                         3,
                         "ollama",
                         "qwen2.5:14b",
                         87.5,
                         {{"json_valid", 100.0}, {"durasi", 75.0}}}}};
}

LocationLibrary sample(LocationLibrary* /*tag*/) {
    Location l;
    l.id = "pantai-contoh";
    l.name = "Pantai Contoh";
    l.theme = Theme::Beach;
    l.subtype = "pasir_putih";
    l.region = "Kota Fiktif";
    l.latitude = -8.1;
    l.longitude = 110.5;
    l.travel_time = "2 jam dari rumah";
    l.ticket = "Rp10.000 per orang (catatan sendiri)";
    l.facilities = {"toilet", "warung"};
    l.child_friendly = true;
    l.safety_notes = "Ombak besar sore hari.";
    l.kids_score = 4.5;
    l.projects = {"pantai-juli"};
    l.updated_at = "2026-12-19T08:00:00Z";
    return LocationLibrary{1, {l}};
}
ReviewList sample(ReviewList* /*tag*/) {
    Review r;
    r.id = "evaluasi-2026-12-14";
    r.created_at = "2026-12-14T12:00:00Z";
    r.period_start = "2026-09-01";
    r.period_end = "2026-12-14";
    r.still_fun = FunAnswer::Somewhat;
    r.keep = "trip santai";
    r.change = "kurangi drone";
    r.stats = {3, 7, 5, 11.5, 3.8, 3, 2};
    return ReviewList{1, {r}};
}

NarrationList sample(NarrationList* /*tag*/) {
    NarrationTake t;
    t.id = "intro-1";
    t.slot = NarrationSlot::Intro;
    t.label = "Sambutan";
    t.raw_file = "narration/intro-1.raw.webm";
    t.processed_file = "narration/intro-1.wav";
    t.noise_filter = NoiseFilter::Arnndn;
    t.duration_s = 8.5;
    t.loudness_lufs = -18.1;
    t.target_lufs = -18.0;
    t.created_at = "2026-12-20T08:00:00Z";
    return NarrationList{1, -18.0, {t}};
}

ColorMatch sample(ColorMatch* /*tag*/) {
    DeviceColor phone{"HP Contoh",    12, 340.0, 30, {120.0, 110.0, 100.0}, {50.0, 48.0, 45.0}, {1.0, 1.0, 1.0},
                      {0.0, 0.0, 0.0}};
    DeviceColor action{"Kamera Aksi",       4, 90.0, 10, {100.0, 115.0, 130.0}, {40.0, 45.0, 50.0}, {1.25, 1.07, 0.9},
                       {-5.0, -13.0, -17.0}};
    return ColorMatch{1, true, "HP Contoh", false, {phone, action}, "2026-12-20T08:00:00Z", "abc123"};
}

ShotHistory sample(ShotHistory* /*tag*/) {
    return ShotHistory{1,
                       {{"pantai-juli",
                         Theme::Beach,
                         {"pasir_putih"},
                         "2026-12-05T21:00:00Z",
                         {{"reaksi", 40.0}, {"establishing", 30.0}},
                         10,
                         8}}};
}

template <class T>
T sample_of() {
    return sample(static_cast<T*>(nullptr));
}

const tc::SchemaRegistry& schemas() {
    return tc::SchemaRegistry::builtin();
}

}  // namespace

TEMPLATE_TEST_CASE("model round-trips through JSON and matches its schema", "[models]", Project, Brief, ShotList,
                   ClipList, Transcript, SceneList, GapReport, EditPlan, MusicPlan, MusicLibrary, MusicHistory,
                   RenderInfo, ThumbnailSet, YoutubeMetadata, QualityReport, BackupStatus, WorkLog, Costs, KidsRating,
                   JobList, FeedbackList, FewShotSet, EvalHistory, ShotHistory, LocationLibrary, ReviewList,
                   SongSearchList, NarrationList, ColorMatch) {
    const TestType original = sample_of<TestType>();
    const json first = original;
    const auto kind = DocumentTraits<TestType>::kind;

    auto violations = schemas().violations(kind, first);
    REQUIRE(violations.has_value());
    INFO(first.dump(2));
    for (const auto& v : *violations) {
        UNSCOPED_INFO(v.pointer << ": " << v.message);
    }
    CHECK(violations->empty());

    const auto restored = first.get<TestType>();
    const json second = restored;
    CHECK(first == second);
    CHECK(first.at("schema_version") == DocumentTraits<TestType>::version);
}

TEMPLATE_TEST_CASE("schema rejects documents without schema_version or with unknown keys", "[models]", Project, Brief,
                   ShotList, ClipList, Transcript, SceneList, GapReport, EditPlan, MusicPlan, MusicLibrary,
                   MusicHistory, RenderInfo, ThumbnailSet, YoutubeMetadata, QualityReport, BackupStatus, WorkLog, Costs,
                   KidsRating, JobList, FeedbackList, FewShotSet, EvalHistory, ShotHistory, LocationLibrary, ReviewList,
                   SongSearchList, NarrationList, ColorMatch) {
    const auto kind = DocumentTraits<TestType>::kind;
    json doc = sample_of<TestType>();

    json without_version = doc;
    without_version.erase("schema_version");
    CHECK_FALSE(schemas().violations(kind, without_version)->empty());

    json with_typo = doc;
    with_typo["unknown_key_typo"] = 1;
    CHECK_FALSE(schemas().violations(kind, with_typo)->empty());

    CHECK_FALSE(schemas().violations(kind, json::array())->empty());
}

TEST_CASE("absent optional fields are omitted, not written as null", "[models]") {
    Clip clip;
    clip.id = "c1";
    clip.source_path = "/x.mp4";
    const json j = clip;
    CHECK_FALSE(j.contains("gps"));
    CHECK_FALSE(j.contains("proxy_path"));
    CHECK_FALSE(j.contains("recorded_at"));
    const auto back = j.get<Clip>();
    CHECK_FALSE(back.gps.has_value());
}

TEST_CASE("missing optional keys reset optionals and keep defaults", "[models]") {
    const json j = {
        {"schema_version", 1}, {"format", "shorts"}, {"target_duration_s", 45}, {"sections", json::array()}};
    const auto plan = j.get<EditPlan>();
    CHECK(plan.end_screen_s == 20.0);
    CHECK_FALSE(plan.generated_by.has_value());
}

TEST_CASE("schemas reject wrong values", "[models]") {
    json project = sample_of<Project>();

    SECTION("unknown status") {
        project["status"] = "selesai";
        CHECK_FALSE(schemas().violations("project", project)->empty());
    }
    SECTION("unsafe project id") {
        project["id"] = "../rumah";
        CHECK_FALSE(schemas().violations("project", project)->empty());
    }
    SECTION("wrong date format") {
        project["trip_start"] = "05/12/2026";
        CHECK_FALSE(schemas().violations("project", project)->empty());
    }
    SECTION("no input folder") {
        project["input_dirs"] = json::array();
        CHECK_FALSE(schemas().violations("project", project)->empty());
    }
    SECTION("negative clip duration") {
        json clips = sample_of<ClipList>();
        clips["clips"][0]["duration_s"] = -1;
        CHECK_FALSE(schemas().violations("clips", clips)->empty());
    }
    SECTION("kid score out of range") {
        json kids = sample_of<KidsRating>();
        kids["kids"][0]["scores"]["fun"] = 6;
        CHECK_FALSE(schemas().violations("kids_rating", kids)->empty());
    }
    SECTION("title longer than YouTube allows") {
        json yt = sample_of<YoutubeMetadata>();
        yt["titles"][0] = std::string(101, 'x');
        CHECK_FALSE(schemas().violations("youtube", yt)->empty());
    }
    SECTION("edit plan without sections") {
        json plan = sample_of<EditPlan>();
        plan["sections"] = json::array();
        CHECK_FALSE(schemas().violations("edit_plan", plan)->empty());
    }
    SECTION("bad sha256") {
        json backup = sample_of<BackupStatus>();
        backup["copies"][0]["files"][0]["sha256"] = "abc";
        CHECK_FALSE(schemas().violations("backup", backup)->empty());
    }
}

TEST_CASE("edit plan file names follow the format", "[models]") {
    CHECK(edit_plan_file("panduan_keluarga") == "edit_plan.panduan_keluarga.json");
    CHECK(edit_plan_file("shorts", true) == "edit_plan.shorts.ai.json");
}
