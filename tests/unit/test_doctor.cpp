#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/Doctor.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;

namespace {

const std::string kOllama = "http://127.0.0.1:11434";

Config base_config() {
    Config c;
    c.whisper.model = "ggml-test.bin";
    c.llm.fallback = "ollama:qwen2.5:7b";
    c.llm.routing = {
        {"clip_summary", "ollama:qwen2.5:7b"}, {"vision_keyframe", "ollama:qwen2.5vl:3b"}, {"story_plan", "premium"}};
    return c;
}

struct Fixture {
    test::TempDir dir;
    Paths paths{dir.path()};
    test::FakeProcessRunner process;
    test::FakeHttpClient http;
    test::FakeSystemProbe system;
    Config config = base_config();

    Fixture() {
        REQUIRE(paths.ensure_layout().has_value());
        system.ram = 32 * test::kGiB;
        system.disk = 500 * test::kGiB;
    }

    void install_everything() {
        process.programs["ffmpeg"] = {0, "ffmpeg version 6.1.1-3ubuntu5 Copyright (c) 2000-2023\n", ""};
        process.programs["ffprobe"] = {0, "ffprobe version 6.1.1-3ubuntu5 Copyright\n", ""};
        process.programs["magick"] = {0, "Version: ImageMagick 7.1.1-41 Q16-HDRI x86_64 https://imagemagick.org\n", ""};
        process.programs["nvidia-smi"] = {0, "NVIDIA GeForce RTX 3060, 12288, 9216\n", ""};
        process.by_command["ffmpeg -encoders"] = {0, " V....D h264_nvenc  NVIDIA NVENC H.264 encoder\n", ""};
        http.responses[kOllama + "/api/version"] = {200, R"({"version":"0.40.23"})"};
        http.responses[kOllama + "/api/tags"] = {
            200, R"({"models":[{"name":"qwen2.5:7b"},{"name":"qwen2.5vl:3b"},{"name":"other"}]})"};
        test::write_file(paths.models_dir() / "ggml-test.bin", "model-bytes");
        test::write_file(paths.models_dir() / config.shorts.person_model, "pb");
        test::write_file(paths.models_dir() / config.shorts.person_model_config, "pbtxt");
    }

    DoctorReport run() { return run_doctor(config, paths, DoctorDeps{process, http, system}); }
};

CheckLevel level(const DoctorReport& r, const std::string& id) {
    const auto* check = r.find(id);
    REQUIRE(check != nullptr);
    return check->level;
}

}  // namespace

TEST_CASE("everything installed is all green", "[doctor]") {
    Fixture f;
    f.install_everything();
    const auto report = f.run();
    for (const auto& c : report.checks) {
        INFO(c.id << ": " << c.detail << " | " << c.fix);
        CHECK(c.level == CheckLevel::Ok);
        CHECK(c.fix.empty());
    }
    CHECK_FALSE(report.has_failures());
    CHECK_THAT(report.find("ffmpeg")->detail, ContainsSubstring("6.1.1"));
    CHECK_THAT(report.find("magick")->detail, ContainsSubstring("7.1.1-41"));
    CHECK_THAT(report.find("gpu")->detail, ContainsSubstring("RTX 3060"));
    CHECK_THAT(report.find("gpu")->detail, ContainsSubstring("12.0 GB"));
    CHECK_THAT(report.find("gpu")->detail, ContainsSubstring("bebas 9.0 GB"));
    CHECK_THAT(report.find("nvenc")->detail, ContainsSubstring("NVENC"));
    CHECK_THAT(report.to_text(false), ContainsSubstring("Sistem siap dipakai"));
    CHECK(report.to_json()["ok"] == true);
}

TEST_CASE("missing tools are red with a fix", "[doctor]") {
    Fixture f;  // nothing installed, Ollama down
    const auto report = f.run();
    CHECK(report.has_failures());
    for (const char* id : {"ffmpeg", "ffprobe", "magick", "ollama", "whisper_model"}) {
        INFO(id);
        CHECK(level(report, id) == CheckLevel::Fail);
        CHECK_FALSE(report.find(id)->fix.empty());
    }
    CHECK(level(report, "ollama_models") == CheckLevel::Warn);
    CHECK(level(report, "gpu") == CheckLevel::Warn);
    CHECK(level(report, "nvenc") == CheckLevel::Warn);
    CHECK_THAT(report.find("ffmpeg")->fix, ContainsSubstring("apt install ffmpeg"));
    CHECK_THAT(report.find("ollama")->fix, ContainsSubstring("ollama serve"));
    CHECK_THAT(report.find("whisper_model")->fix, ContainsSubstring("ggml-test.bin"));
    // The person model is optional: Shorts fall back to a centre crop.
    CHECK(level(report, "person_model") == CheckLevel::Warn);
    CHECK_THAT(report.find("person_model")->fix, ContainsSubstring("09-format-tema.md"));
    CHECK_THAT(report.find("person_model")->detail, ContainsSubstring("ssd_mobilenet"));

    const auto text = report.to_text(false);
    CHECK_THAT(text, ContainsSubstring("merah"));
    CHECK_THAT(text, ContainsSubstring("Perbaiki semua yang merah"));
    CHECK(report.to_json()["ok"] == false);
    CHECK(report.to_json()["checks"][1]["level"] == "merah");
}

TEST_CASE("tool that exits with an error is red", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.process.programs["ffprobe"] = {1, "", "error"};
    CHECK(level(f.run(), "ffprobe") == CheckLevel::Fail);
}

TEST_CASE("ImageMagick 6 is not enough", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.process.programs["magick"] = {0, "Version: ImageMagick 6.9.12-98 Q16 x86_64\n", ""};
    const auto report = f.run();
    CHECK(level(report, "magick") == CheckLevel::Fail);
    CHECK_THAT(report.find("magick")->detail, ContainsSubstring("perlu versi 7"));
    CHECK_THAT(report.find("magick")->fix, ContainsSubstring("AppImage"));
}

TEST_CASE("missing Ollama models list the pull commands", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.http.responses[kOllama + "/api/tags"] = {200, R"({"models":[{"name":"qwen2.5:7b"}]})"};
    const auto report = f.run();
    CHECK(level(report, "ollama_models") == CheckLevel::Fail);
    CHECK_THAT(report.find("ollama_models")->fix, ContainsSubstring("ollama pull qwen2.5vl:3b"));
    CHECK_THAT(report.find("ollama_models")->detail, ContainsSubstring("qwen2.5vl:3b"));
}

TEST_CASE("untagged model names match :latest", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.config.llm.routing["music_tagging"] = "ollama:llava";
    f.http.responses[kOllama + "/api/tags"] = {
        200, R"({"models":[{"name":"qwen2.5:7b"},{"name":"qwen2.5vl:3b"},{"name":"llava:latest"}]})"};
    CHECK(level(f.run(), "ollama_models") == CheckLevel::Ok);
}

TEST_CASE("Ollama answering garbage is treated as down", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.http.responses[kOllama + "/api/version"] = {200, "<html>"};
    CHECK(level(f.run(), "ollama") == CheckLevel::Fail);
    f.http.responses[kOllama + "/api/version"] = {500, "{}"};
    CHECK(level(f.run(), "ollama") == CheckLevel::Fail);
}

TEST_CASE("CPU-only machine: GPU and encoder are yellow, not red", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.process.programs.erase("nvidia-smi");
    f.process.by_command.clear();
    const auto report = f.run();
    CHECK(level(report, "gpu") == CheckLevel::Warn);
    CHECK(level(report, "nvenc") == CheckLevel::Warn);
    CHECK_THAT(report.find("nvenc")->detail, ContainsSubstring("libx264"));
    CHECK_FALSE(report.has_failures());
}

TEST_CASE("NVENC forced in config without NVIDIA is red", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.process.programs.erase("nvidia-smi");
    f.config.render.encoder = "nvenc";
    CHECK(level(f.run(), "nvenc") == CheckLevel::Fail);
}

TEST_CASE("Vulkan GPUs are detected; WSL Direct3D12 is experimental", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.process.programs.erase("nvidia-smi");

    f.process.programs["vulkaninfo"] = {0,
                                        "GPU0:\n\tdeviceName         = llvmpipe (LLVM 17.0.6, 256 bits)\n"
                                        "GPU1:\n\tdeviceName         = AMD Radeon RX 7600\n",
                                        ""};
    auto report = f.run();
    CHECK(level(report, "gpu") == CheckLevel::Ok);
    CHECK_THAT(report.find("gpu")->detail, ContainsSubstring("AMD Radeon RX 7600 (Vulkan)"));

    f.process.programs["vulkaninfo"] = {0, "\tdeviceName = Microsoft Direct3D12 (AMD Radeon(TM) Graphics)\n", ""};
    report = f.run();
    CHECK(level(report, "gpu") == CheckLevel::Warn);
    CHECK_THAT(report.find("gpu")->detail, ContainsSubstring("eksperimental"));

    f.process.programs["vulkaninfo"] = {0, "\tdeviceName = llvmpipe (LLVM)\n", ""};
    CHECK(level(f.run(), "gpu") == CheckLevel::Warn);
}

TEST_CASE("nvidia-smi with unreadable memory still reports the GPU", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.process.programs["nvidia-smi"] = {0, "NVIDIA Tesla, [N/A]\n", ""};
    const auto report = f.run();
    CHECK(level(report, "gpu") == CheckLevel::Ok);
    CHECK_THAT(report.find("gpu")->detail, ContainsSubstring("NVIDIA Tesla"));
}

TEST_CASE("14B models need a big GPU", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.config.llm.fallback = "ollama:qwen2.5:14b";
    f.http.responses[kOllama + "/api/tags"] = {
        200, R"({"models":[{"name":"qwen2.5:7b"},{"name":"qwen2.5vl:3b"},{"name":"qwen2.5:14b"}]})"};
    CHECK(level(f.run(), "vram") == CheckLevel::Ok);  // 12 GB RTX 3060

    f.process.programs["nvidia-smi"] = {0, "NVIDIA GeForce RTX 3050, 8192\n", ""};
    auto report = f.run();
    CHECK(level(report, "vram") == CheckLevel::Warn);
    CHECK_THAT(report.find("vram")->fix, ContainsSubstring("qwen2.5:7b"));

    f.process.programs.erase("nvidia-smi");
    CHECK(level(f.run(), "vram") == CheckLevel::Warn);
}

TEST_CASE("RAM thresholds", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.system.ram = 6 * test::kGiB;
    CHECK_THAT(f.run().find("ram")->fix, ContainsSubstring(".wslconfig"));
    f.system.ram = 12 * test::kGiB;
    CHECK(level(f.run(), "ram") == CheckLevel::Warn);
    f.system.ram = std::nullopt;
    CHECK(level(f.run(), "ram") == CheckLevel::Warn);
}

TEST_CASE("disk thresholds", "[doctor]") {
    Fixture f;
    f.install_everything();
    f.system.disk = 10 * test::kGiB;
    CHECK(level(f.run(), "disk") == CheckLevel::Fail);
    f.system.disk = 100 * test::kGiB;
    CHECK(level(f.run(), "disk") == CheckLevel::Warn);
    f.system.disk = std::nullopt;
    CHECK(level(f.run(), "disk") == CheckLevel::Warn);

    // Brand: empty is fine; a font without a free licence is a warning.
    CHECK(level(f.run(), "brand") == CheckLevel::Ok);
    test::write_file(f.paths.brand_dir() / "fonts" / "Toko.ttf", "font");
    CHECK(level(f.run(), "brand") == CheckLevel::Warn);
    test::write_file(f.paths.brand_dir() / "fonts" / "OFL.txt", "SIL Open Font License, Version 1.1");
    test::write_file(f.paths.brand_dir() / "logo.png", "png");
    CHECK(level(f.run(), "brand") == CheckLevel::Ok);
}

TEST_CASE("unwritable data folder is red", "[doctor]") {
    Fixture f;
    f.install_everything();
    const Paths missing(f.dir.path() / "does" / "not" / "exist");
    const auto report = run_doctor(f.config, missing, DoctorDeps{f.process, f.http, f.system});
    CHECK(level(report, "data_dir") == CheckLevel::Fail);
}

TEST_CASE("colored text output uses ANSI codes", "[doctor]") {
    Fixture f;
    const auto text = f.run().to_text(true);
    CHECK_THAT(text, ContainsSubstring("\033[31m"));
    CHECK_THAT(text, ContainsSubstring("\033[0m"));
}

TEST_CASE("doctor never runs a shell", "[doctor]") {
    Fixture f;
    f.install_everything();
    (void)f.run();
    for (const auto& call : f.process.calls) {
        CHECK(call.front() != "sh");
        CHECK(call.front() != "bash");
        CHECK(call.front() != "cmd");
    }
}
