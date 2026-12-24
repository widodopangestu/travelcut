// Scene detection and footage checks with the real ffmpeg on synthetic clips. The LLM is a fake.

#include <catch2/catch_test_macros.hpp>

#include "core/Document.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"
#include "stages/AnalyzeStage.hpp"
#include "stages/IngestStage.hpp"
#include "support/StageFixture.hpp"

using namespace tc;
namespace fs = std::filesystem;
using models::IssueType;

namespace {

void ffmpeg(std::vector<std::string> args) {
    ReprocProcessRunner runner;
    args.insert(args.begin(), {"ffmpeg", "-hide_banner", "-nostdin", "-y", "-loglevel", "error"});
    auto r = runner.run(args, ProcessOptions::with_timeout(std::chrono::seconds(120)));
    REQUIRE(r.has_value());
    INFO(r->err);
    REQUIRE(r->exit_code == 0);
}

void clip(const fs::path& out, const std::string& video, const std::string& audio, const std::string& time) {
    ffmpeg({"-f", "lavfi", "-i", video, "-f", "lavfi", "-i", audio, "-t", "4", "-c:v", "libx264", "-pix_fmt", "yuv420p",
            "-c:a", "aac", "-metadata", "creation_time=" + time, out.string()});
}

void make_footage(const fs::path& dir) {
    // 1. Clean clip with a hard cut at 3 s.
    ffmpeg({"-f",
            "lavfi",
            "-i",
            "testsrc2=size=1280x720:rate=30:duration=3",
            "-f",
            "lavfi",
            "-i",
            "mandelbrot=size=1280x720:rate=30",
            "-f",
            "lavfi",
            "-i",
            "sine=frequency=300:sample_rate=48000",
            "-filter_complex",
            "[1:v]trim=duration=3,setpts=PTS-STARTPTS[b];[0:v][b]concat=n=2:v=1:a=0[v]",
            "-map",
            "[v]",
            "-map",
            "2:a",
            "-t",
            "6",
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv420p",
            "-c:a",
            "aac",
            "-metadata",
            "creation_time=2026-07-01T01:00:00Z",
            (dir / "A_potong.mp4").string()});
    // 2. Hand shake (random crop offset every frame) with wind rumble.
    clip(dir / "B_goyang.mp4",
         "testsrc2=size=1400x800:rate=30,crop=1280:720:60+50*(random(0)-0.5):40+40*(random(1)-0.5)",
         "anoisesrc=color=brown:amplitude=0.9:sample_rate=48000,lowpass=f=120", "2026-07-01T01:01:00Z");
    // 3. Very dark picture with loud surf-like noise.
    clip(dir / "C_gelap.mp4", "testsrc2=size=1280x720:rate=30,lutyuv=y=16+(val-16)*0.08",
         "anoisesrc=color=white:amplitude=0.6:sample_rate=48000", "2026-07-01T01:02:00Z");
    // 4. Out of focus.
    clip(dir / "D_blur.mp4", "testsrc2=size=1280x720:rate=30,gblur=sigma=14", "sine=frequency=500:sample_rate=48000",
         "2026-07-01T01:03:00Z");
}

bool has(const models::Scene& s, IssueType type) {
    return std::ranges::any_of(s.issues, [&](const auto& i) { return i.type == type; });
}

std::vector<models::Scene> scenes_of(const models::SceneList& list, std::string_view prefix) {
    std::vector<models::Scene> out;
    for (const auto& s : list.scenes) {
        if (s.clip_id.starts_with(prefix)) {
            out.push_back(s);
        }
    }
    return out;
}

class CountingVision final : public ILlmProvider {
public:
    explicit CountingVision(int& calls) : calls_(calls) {}
    [[nodiscard]] std::string id() const override { return "ollama:palsu"; }
    [[nodiscard]] bool supports_images() const override { return true; }
    Result<LlmResponse> complete_json(const LlmRequest& request, std::stop_token /*stop*/) override {
        ++calls_;
        return LlmResponse{{{"description", "Pola uji berwarna."},
                            {"category", "detail"},
                            {"scores", {{"beauty", 3}, {"family", 0}, {"moment", 1}}}},
                           {"ollama", "palsu", request.prompt, request.prompt_version}};
    }

private:
    int& calls_;
};

}  // namespace

TEST_CASE("analyze real footage: cuts, shake, darkness, blur, wind and surf", "[analyze][ffmpeg]") {
    test::StageFixture f;
    make_footage(f.footage);
    ReprocProcessRunner process;
    const SystemProbe system;
    auto ctx = f.ctx();
    IngestStage ingest(process, system);
    REQUIRE(ingest.run(ctx).has_value());

    int calls = 0;
    AnalyzeStage analyze(process, [&calls](std::string_view) -> Result<std::unique_ptr<ILlmProvider>> {
        return std::unique_ptr<ILlmProvider>(std::make_unique<CountingVision>(calls));
    });
    auto result = analyze.run(ctx);
    INFO((result ? std::string() : result.error().message + "\n" + result.error().detail));
    REQUIRE(result.has_value());
    auto list = load_document<models::SceneList>(f.project_dir() / "scenes.json");
    REQUIRE(list.has_value());
    std::string summary;  // shown when a check fails, to tune thresholds
    for (const auto& s : list->scenes) {
        summary += s.id + " " + std::to_string(s.start_s) + "-" + std::to_string(s.end_s) +
                   " sharp=" + (s.keyframes.empty() ? std::string("-") : std::to_string(s.keyframes[0].sharpness));
        for (const auto& i : s.issues) {
            summary += " " + nlohmann::json(i).dump();
        }
        summary += "\n";
    }
    INFO(summary);

    const auto cut = scenes_of(*list, "a-potong");
    REQUIRE(cut.size() == 2);
    CHECK(std::abs(cut[0].end_s - 3.0) < 0.4);
    for (const auto& s : cut) {
        CHECK(s.issues.empty());
        CHECK_FALSE(s.description.empty());
    }

    const auto shaky = scenes_of(*list, "b-goyang");
    REQUIRE(shaky.size() == 1);
    CHECK(has(shaky[0], IssueType::Shaky));
    CHECK(has(shaky[0], IssueType::Wind));

    const auto dark = scenes_of(*list, "c-gelap");
    REQUIRE(dark.size() == 1);
    CHECK(has(dark[0], IssueType::TooDark));
    CHECK_FALSE(has(dark[0], IssueType::Blurry));  // darkness is reported, not blur
    CHECK(has(dark[0], IssueType::Noise));
    CHECK_FALSE(has(dark[0], IssueType::Shaky));

    const auto blur = scenes_of(*list, "d-blur");
    REQUIRE(blur.size() == 1);
    CHECK(has(blur[0], IssueType::Blurry));
    CHECK_FALSE(has(blur[0], IssueType::Shaky));
    REQUIRE_FALSE(blur[0].keyframes.empty());
    CHECK(blur[0].keyframes[0].blurry);
    CHECK(blur[0].description.empty());  // never sent to the LLM

    for (const auto& s : list->scenes) {
        for (const auto& k : s.keyframes) {
            CHECK(fs::exists(f.project_dir() / k.path));
        }
    }
    CHECK(calls == static_cast<int>(list->scenes.size()) - 1);
}
