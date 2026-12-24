#include "core/Doctor.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

#include "core/Brand.hpp"
#include "core/Version.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
constexpr double kMinRamGiB = 8.0;
constexpr double kRecommendedRamGiB = 16.0;
constexpr double kMinDiskGiB = 20.0;
constexpr double kRecommendedDiskGiB = 200.0;
constexpr double kLargeModelVramGiB = 12.0;
constexpr auto kHttpTimeout = std::chrono::seconds(3);
constexpr auto kToolTimeout = std::chrono::seconds(15);

const char* const kWhisperModelUrl = "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/";
const char* const kGuide = "Lihat docs/panduan/01-instalasi.md.";

std::string first_line(const std::string& text) {
    const auto end = text.find_first_of("\r\n");
    return end == std::string::npos ? text : text.substr(0, end);
}

std::string trim(std::string s) {
    const auto not_space = [](unsigned char c) { return std::isspace(c) == 0; };
    s.erase(s.begin(), std::ranges::find_if(s, not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

std::string gib(double bytes) {
    return std::format("{:.1f} GB", bytes / kGiB);
}

// "ffmpeg version 6.1.1-3ubuntu5 Copyright ..." -> "6.1.1-3ubuntu5"
std::string word_after(const std::string& line, const std::string& marker) {
    const auto pos = line.find(marker);
    if (pos == std::string::npos) {
        return {};
    }
    std::istringstream in(line.substr(pos + marker.size()));
    std::string word;
    in >> word;
    return word;
}

struct Gpu {
    std::string name;
    std::optional<double> vram_gib;
    std::optional<double> free_vram_gib;  // now, before TravelCut releases Ollama's models
    bool nvidia{false};
    bool experimental{false};
};

DoctorCheck check_data_dir(const Paths& paths) {
    DoctorCheck check{"data_dir", "Folder data", CheckLevel::Ok, paths.root().string(), ""};
    const fs::path probe = paths.root() / ".doctor-write-test";
    {
        std::ofstream out(probe);
        out << "ok";
        if (!out) {
            check.level = CheckLevel::Fail;
            check.detail = paths.root().string() + " tidak bisa ditulis";
            check.fix = "Periksa izin folder itu, atau pilih lokasi lain dengan --data-dir <folder>.";
        }
    }
    std::error_code ec;
    fs::remove(probe, ec);
    return check;
}

// The brand folder is optional; a font there without a free licence is never used.
DoctorCheck check_brand(const Paths& paths) {
    DoctorCheck check{"brand", "Folder brand", CheckLevel::Ok, "", ""};
    const auto brand = scan_brand(paths.brand_dir());
    std::vector<std::string> found;
    if (brand.logo || brand.intro) {
        found.emplace_back(brand.intro ? "intro animasi" : "logo");
    }
    if (brand.outro || brand.end_screen) {
        found.emplace_back("latar end screen");
    }
    std::size_t usable = 0;
    std::vector<std::string> refused;
    for (const auto& f : brand.fonts) {
        if (f.usable()) {
            ++usable;
        } else {
            refused.push_back(f.name);
        }
    }
    if (usable > 0) {
        found.push_back(std::format("{} font berlisensi bebas", usable));
    }
    check.detail = found.empty() ? "kosong (logo dan font channel opsional)" : "";
    for (std::size_t i = 0; i < found.size(); ++i) {
        check.detail += (i == 0 ? "" : ", ") + found[i];
    }
    if (!refused.empty()) {
        check.level = CheckLevel::Warn;
        check.detail += std::format("; {} font tanpa lisensi bebas tidak dipakai: {}", refused.size(), refused.front());
        check.fix =
            "Simpan OFL.txt dari situs font itu di folder yang sama, atau hapus fontnya (halaman Brand). "
            "Panduan: docs/panduan/13-audio-warna-brand.md";
    }
    return check;
}

DoctorCheck check_simple_tool(IProcessRunner& process, const std::string& id, const std::string& title,
                              const std::string& program, const std::string& fix) {
    DoctorCheck check{id, title, CheckLevel::Ok, "", ""};
    auto result = process.run({program, "-hide_banner", "-version"}, ProcessOptions::with_timeout(kToolTimeout));
    if (!result || result->exit_code != 0) {
        check.level = CheckLevel::Fail;
        check.detail = result ? "\"" + program + "\" gagal dijalankan" : "\"" + program + "\" tidak ditemukan";
        check.fix = fix;
        return check;
    }
    const std::string version = word_after(first_line(result->out), "version ");
    check.detail = version.empty() ? first_line(result->out) : "versi " + version;
    return check;
}

DoctorCheck check_magick(IProcessRunner& process, const Config& config) {
    DoctorCheck check{"magick", "ImageMagick 7", CheckLevel::Ok, "", ""};
    const std::string fix =
        "Pasang ImageMagick 7 dan pastikan perintah \"magick\" bisa dijalankan. Di Ubuntu, "
        "paket apt masih versi 6: unduh AppImage dari imagemagick.org. Di macOS: brew install imagemagick. " +
        std::string(kGuide);
    auto result = process.run({config.tools.magick, "-version"}, ProcessOptions::with_timeout(kToolTimeout));
    if (!result || result->exit_code != 0) {
        check.level = CheckLevel::Fail;
        check.detail = "\"" + config.tools.magick + "\" tidak ditemukan";
        check.fix = fix;
        return check;
    }
    const std::string version = word_after(first_line(result->out), "ImageMagick ");
    if (version.empty() || version.front() != '7') {
        check.level = CheckLevel::Fail;
        check.detail = version.empty() ? "versi tidak dikenali" : "versi " + version + " (perlu versi 7)";
        check.fix = fix;
        return check;
    }
    check.detail = "versi " + version;
    return check;
}

std::optional<nlohmann::json> get_json(IHttpClient& http, const std::string& url) {
    auto response = http.get(url, kHttpTimeout);
    if (!response || response->status != 200) {  // NOLINT(readability-magic-numbers)
        return std::nullopt;
    }
    auto parsed = nlohmann::json::parse(response->body, nullptr, false);
    if (parsed.is_discarded()) {
        return std::nullopt;
    }
    return parsed;
}

std::string normalize_model(const std::string& name) {
    return name.find(':') == std::string::npos ? name + ":latest" : name;
}

std::vector<DoctorCheck> check_ollama(IHttpClient& http, const Config& config) {
    std::vector<DoctorCheck> checks;
    DoctorCheck server{"ollama", "Ollama", CheckLevel::Ok, "", ""};
    const auto version = get_json(http, config.ollama.url + "/api/version");
    if (!version) {
        server.level = CheckLevel::Fail;
        server.detail = "tidak berjalan di " + config.ollama.url;
        server.fix =
            "Jalankan \"ollama serve\" (atau buka aplikasi Ollama), lalu ulangi travelcut doctor. Jika "
            "Ollama berjalan di alamat lain, ubah ollama.url di config.yaml.";
        checks.push_back(server);
        checks.push_back(DoctorCheck{"ollama_models", "Model Ollama", CheckLevel::Warn,
                                     "belum bisa dicek karena Ollama tidak berjalan",
                                     "Nyalakan Ollama lalu ulangi travelcut doctor."});
        return checks;
    }
    server.detail = "versi " + version->value("version", std::string("?")) + " di " + config.ollama.url;
    checks.push_back(server);

    DoctorCheck models{"ollama_models", "Model Ollama", CheckLevel::Ok, "", ""};
    std::set<std::string> installed;
    if (const auto tags = get_json(http, config.ollama.url + "/api/tags"); tags && tags->contains("models")) {
        for (const auto& model : (*tags)["models"]) {
            if (model.contains("name") && model["name"].is_string()) {
                installed.insert(normalize_model(model["name"].get<std::string>()));
            }
        }
    }
    std::vector<std::string> missing;
    for (const auto& model : config.ollama_models()) {
        if (!installed.contains(normalize_model(model))) {
            missing.push_back(model);
        }
    }
    if (missing.empty()) {
        models.detail = std::to_string(config.ollama_models().size()) + " model tersedia";
    } else {
        models.level = CheckLevel::Fail;
        std::string list;
        std::string commands;
        for (const auto& model : missing) {
            list += (list.empty() ? "" : ", ") + model;
            commands += (commands.empty() ? "" : " && ") + std::string("ollama pull ") + model;
        }
        models.detail = "belum diunduh: " + list;
        models.fix =
            "Jalankan: " + commands + ". Atau ganti model di bagian llm.routing / llm.fallback di config.yaml.";
    }
    checks.push_back(models);
    return checks;
}

DoctorCheck check_whisper_model(const Config& config, const Paths& paths) {
    DoctorCheck check{"whisper_model", "Model whisper", CheckLevel::Ok, "", ""};
    const fs::path file = paths.models_dir() / config.whisper.model;
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size == 0) {
        check.level = CheckLevel::Fail;
        check.detail = config.whisper.model + " tidak ada di " + paths.models_dir().string();
        check.fix = "Unduh " + std::string(kWhisperModelUrl) + config.whisper.model + " ke folder " +
                    paths.models_dir().string() + ".";
        return check;
    }
    check.detail = config.whisper.model + " (" + gib(static_cast<double>(size)) + ")";
    return check;
}

// Optional: without the person model, Shorts crop wide clips in the middle.
DoctorCheck check_person_model(const Config& config, const Paths& paths) {
    DoctorCheck check{"person_model", "Model deteksi orang (Shorts)", CheckLevel::Ok, "", ""};
    std::vector<std::string> missing;
    for (const auto& name : {config.shorts.person_model, config.shorts.person_model_config}) {
        std::error_code ec;
        if (!name.empty() && !fs::is_regular_file(paths.models_dir() / name, ec)) {
            missing.push_back(name);
        }
    }
    if (config.shorts.person_model.empty() || !missing.empty()) {
        check.level = CheckLevel::Warn;
        check.detail = missing.empty() ? std::string("shorts.person_model kosong")
                                       : "belum ada di " + paths.models_dir().string() + ": " + missing.front() +
                                             (missing.size() > 1 ? " dan " + missing.back() : "");
        check.fix =
            "Shorts tetap jadi, tetapi crop 9:16 selalu di tengah. Untuk crop yang mengikuti orang, "
            "unduh model sesuai docs/panduan/09-format-tema.md ke " +
            paths.models_dir().string() + ".";
        return check;
    }
    check.detail = config.shorts.person_model;
    return check;
}

std::optional<Gpu> detect_gpu(IProcessRunner& process) {
    auto nvidia =
        process.run({"nvidia-smi", "--query-gpu=name,memory.total,memory.free", "--format=csv,noheader,nounits"},
                    ProcessOptions::with_timeout(kToolTimeout));
    if (nvidia && nvidia->exit_code == 0 && !trim(nvidia->out).empty()) {
        const std::string line = first_line(trim(nvidia->out));
        std::vector<std::string> fields;
        std::istringstream parts(line);
        for (std::string f; std::getline(parts, f, ',');) {
            fields.push_back(trim(f));
        }
        Gpu gpu;
        gpu.nvidia = true;
        gpu.name = fields.empty() ? line : fields[0];
        const auto mib = [](const std::string& text) -> std::optional<double> {
            try {
                return std::stod(text) / 1024.0;  // NOLINT(readability-magic-numbers) MiB -> GiB
            } catch (const std::exception&) {
                return std::nullopt;
            }
        };
        if (fields.size() > 1) {
            gpu.vram_gib = mib(fields[1]);
        }
        if (fields.size() > 2) {
            gpu.free_vram_gib = mib(fields[2]);
        }
        return gpu;
    }
    auto vulkan = process.run({"vulkaninfo", "--summary"}, ProcessOptions::with_timeout(kToolTimeout));
    if (vulkan && vulkan->exit_code == 0) {
        std::istringstream lines(vulkan->out);
        for (std::string line; std::getline(lines, line);) {
            if (line.find("deviceName") == std::string::npos) {
                continue;
            }
            const auto eq = line.find('=');
            const std::string name = eq == std::string::npos ? "" : trim(line.substr(eq + 1));
            if (name.empty() || name.find("llvmpipe") != std::string::npos ||
                name.find("SwiftShader") != std::string::npos) {
                continue;  // software renderers are not GPUs
            }
            Gpu gpu;
            gpu.name = name;
            gpu.experimental = name.find("Direct3D12") != std::string::npos || name.find("Dozen") != std::string::npos;
            return gpu;
        }
    }
    return std::nullopt;
}

DoctorCheck check_gpu(const std::optional<Gpu>& gpu) {
    DoctorCheck check{"gpu", "GPU", CheckLevel::Ok, "", ""};
    if (!gpu) {
        check.level = CheckLevel::Warn;
        check.detail = "tidak ada GPU yang didukung; whisper dan Ollama berjalan di CPU";
        check.fix =
            "Program tetap jalan, hanya lebih lambat. Pakai model yang lebih kecil di config.yaml jika "
            "proses terlalu lama.";
        return check;
    }
    check.detail = gpu->name + (gpu->nvidia ? " (CUDA)" : " (Vulkan)");
    if (gpu->vram_gib) {
        check.detail += ", VRAM " + std::format("{:.1f} GB", *gpu->vram_gib);
        if (gpu->free_vram_gib) {
            check.detail += std::format(" (bebas {:.1f} GB)", *gpu->free_vram_gib);
        }
    }
    if (gpu->experimental) {
        check.level = CheckLevel::Warn;
        check.detail += " lewat lapisan Direct3D12 WSL (eksperimental)";
        check.fix = "Akselerasi GPU di WSL belum stabil untuk GPU ini; anggap semua proses berjalan di CPU.";
    }
    return check;
}

DoctorCheck check_nvenc(IProcessRunner& process, const Config& config, const std::optional<Gpu>& gpu) {
    DoctorCheck check{"nvenc", "Encoder video", CheckLevel::Ok, "", ""};
    bool listed = false;
    if (auto encoders =
            process.run({config.tools.ffmpeg, "-hide_banner", "-encoders"}, ProcessOptions::with_timeout(kToolTimeout));
        encoders && encoders->exit_code == 0) {
        listed = encoders->out.find("h264_nvenc") != std::string::npos;
    }
    if (listed && gpu && gpu->nvidia) {
        check.detail = "NVENC (GPU NVIDIA)";
        return check;
    }
    check.detail = "libx264 (CPU)";
    if (config.render.encoder == "nvenc") {
        check.level = CheckLevel::Fail;
        check.fix = R"(render.encoder di config.yaml diset "nvenc", tapi NVENC tidak tersedia. Ubah ke "auto".)";
    } else {
        check.level = CheckLevel::Warn;
        check.fix = "Render tetap jalan dengan CPU, hanya lebih lambat. Gunakan render --preview saat meninjau.";
    }
    return check;
}

DoctorCheck check_large_models(const Config& config, const std::optional<Gpu>& gpu) {
    DoctorCheck check{"vram", "VRAM untuk model", CheckLevel::Ok, "", ""};
    std::vector<std::string> large;
    for (const auto& model : config.ollama_models()) {
        if (model.find("14b") != std::string::npos || model.find("32b") != std::string::npos ||
            model.find("70b") != std::string::npos) {
            large.push_back(model);
        }
    }
    if (large.empty()) {
        check.detail = "semua model berukuran 7B atau lebih kecil";
        return check;
    }
    const bool enough = gpu && gpu->vram_gib && *gpu->vram_gib >= kLargeModelVramGiB;
    if (enough) {
        check.detail = "VRAM cukup untuk " + large.front();
        return check;
    }
    check.level = CheckLevel::Warn;
    check.detail = large.front() + " butuh VRAM sekitar 10 GB atau lebih; di komputer ini akan sangat lambat";
    check.fix = "Ganti ke model 7B di config.yaml, misalnya llm.fallback: \"ollama:qwen2.5:7b\".";
    return check;
}

DoctorCheck check_ram(const ISystemProbe& system) {
    DoctorCheck check{"ram", "RAM", CheckLevel::Ok, "", ""};
    const auto bytes = system.total_ram_bytes();
    if (!bytes) {
        check.level = CheckLevel::Warn;
        check.detail = "ukuran RAM tidak bisa dibaca";
        return check;
    }
    const double total = static_cast<double>(*bytes) / kGiB;
    check.detail = gib(static_cast<double>(*bytes));
    if (total < kMinRamGiB) {
        check.level = CheckLevel::Warn;
        check.fix = "RAM di bawah 8 GB: model AI bisa gagal dimuat. Di WSL, naikkan batas memory di .wslconfig.";
    } else if (total < kRecommendedRamGiB) {
        check.level = CheckLevel::Warn;
        check.fix = "Di bawah rekomendasi 16 GB. Jalankan satu proses berat dalam satu waktu.";
    }
    return check;
}

DoctorCheck check_disk(const ISystemProbe& system, const Paths& paths) {
    DoctorCheck check{"disk", "Ruang disk", CheckLevel::Ok, "", ""};
    const auto bytes = system.free_disk_bytes(paths.root());
    if (!bytes) {
        check.level = CheckLevel::Warn;
        check.detail = "ruang kosong tidak bisa dibaca";
        return check;
    }
    const double free = static_cast<double>(*bytes) / kGiB;
    check.detail = gib(static_cast<double>(*bytes)) + " kosong di folder data";
    if (free < kMinDiskGiB) {
        check.level = CheckLevel::Fail;
        check.fix = "Kosongkan disk atau pindahkan folder data ke disk lain dengan --data-dir.";
    } else if (free < kRecommendedDiskGiB) {
        check.level = CheckLevel::Warn;
        check.fix = "Disarankan minimal 200 GB kosong untuk footage, proxy, dan file kerja.";
    }
    return check;
}

std::string level_label(CheckLevel level) {
    switch (level) {
    case CheckLevel::Ok:
        return "hijau";
    case CheckLevel::Warn:
        return "kuning";
    case CheckLevel::Fail:
        return "merah";
    }
    return "?";
}

}  // namespace

bool DoctorReport::has_failures() const {
    return std::ranges::any_of(checks, [](const DoctorCheck& c) { return c.level == CheckLevel::Fail; });
}

const DoctorCheck* DoctorReport::find(const std::string& id) const {
    const auto it = std::ranges::find(checks, id, &DoctorCheck::id);
    return it == checks.end() ? nullptr : &*it;
}

nlohmann::json DoctorReport::to_json() const {
    auto items = nlohmann::json::array();
    for (const auto& c : checks) {
        items.push_back(
            {{"id", c.id}, {"title", c.title}, {"level", level_label(c.level)}, {"detail", c.detail}, {"fix", c.fix}});
    }
    return {{"travelcut_version", kVersion}, {"checks", items}, {"ok", !has_failures()}};
}

namespace {

const char* level_color(CheckLevel level) {
    switch (level) {
    case CheckLevel::Ok:
        return "\033[32m";
    case CheckLevel::Warn:
        return "\033[33m";
    case CheckLevel::Fail:
        break;
    }
    return "\033[31m";
}

const char* level_symbol(CheckLevel level) {
    switch (level) {
    case CheckLevel::Ok:
        return "✔";
    case CheckLevel::Warn:
        return "!";
    case CheckLevel::Fail:
        break;
    }
    return "✖";
}

}  // namespace

std::string DoctorReport::to_text(bool color) const {
    const auto paint = [color](CheckLevel level, const std::string& text) {
        if (!color) {
            return text;
        }
        return std::string(level_color(level)) + text + "\033[0m";
    };
    std::string out = std::string("Pemeriksaan sistem TravelCut ") + kVersion + "\n\n";
    int counts[3] = {0, 0, 0};  // NOLINT(cppcoreguidelines-avoid-c-arrays)
    for (const auto& c : checks) {
        out += "  " + paint(c.level, level_symbol(c.level)) + " " + std::format("{:<18}", c.title) + c.detail + "\n";
        if (!c.fix.empty()) {
            out += "      → " + c.fix + "\n";
        }
        ++counts[static_cast<int>(c.level)];  // NOLINT(cppcoreguidelines-pro-bounds-constant-array-index)
    }
    out += std::format("\nRingkasan: {} hijau, {} kuning, {} merah.\n", counts[0], counts[1], counts[2]);
    out += has_failures() ? "Perbaiki semua yang merah sebelum memproses footage.\n" : "Sistem siap dipakai.\n";
    return out;
}

DoctorReport run_doctor(const Config& config, const Paths& paths, DoctorDeps deps) {
    DoctorReport report;
    report.checks.push_back(check_data_dir(paths));
    report.checks.push_back(check_simple_tool(
        deps.process, "ffmpeg", "FFmpeg", config.tools.ffmpeg,
        "Pasang FFmpeg (Ubuntu: sudo apt install ffmpeg; macOS: brew install ffmpeg-full). " + std::string(kGuide)));
    report.checks.push_back(check_simple_tool(deps.process, "ffprobe", "ffprobe", config.tools.ffprobe,
                                              "ffprobe ikut terpasang bersama FFmpeg. " + std::string(kGuide)));
    report.checks.push_back(check_magick(deps.process, config));
    for (auto& check : check_ollama(deps.http, config)) {
        report.checks.push_back(std::move(check));
    }
    report.checks.push_back(check_whisper_model(config, paths));
    report.checks.push_back(check_person_model(config, paths));
    const auto gpu = detect_gpu(deps.process);
    report.checks.push_back(check_gpu(gpu));
    report.checks.push_back(check_nvenc(deps.process, config, gpu));
    report.checks.push_back(check_large_models(config, gpu));
    report.checks.push_back(check_ram(deps.system));
    report.checks.push_back(check_disk(deps.system, paths));
    report.checks.push_back(check_brand(paths));
    return report;
}

}  // namespace tc
