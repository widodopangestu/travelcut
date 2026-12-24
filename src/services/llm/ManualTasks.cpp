#include "services/llm/ManualTasks.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>

#include "core/JsonFile.hpp"
#include "core/Schema.hpp"
#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::string_view kPromptSuffix = ".prompt.md";
constexpr std::size_t kMaxListedProblems = 8;

std::string file_time(const fs::path& file) {
    std::error_code ec;
    const auto t = fs::last_write_time(file, ec);
    if (ec) {
        return {};
    }
    return iso8601_utc(to_system_time(t));
}

std::optional<std::string> read_all(const fs::path& file) {
    auto text = read_text_file(file);
    return text ? std::optional<std::string>(std::move(*text)) : std::nullopt;
}

// Index just past the balanced value starting at `open`, or npos.
std::size_t balanced_end(std::string_view text, std::size_t open) {
    std::vector<char> stack;
    bool in_string = false;
    bool escaped = false;
    for (std::size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_string = false;
            }
            continue;
        }
        if (c == '"') {
            in_string = true;
        } else if (c == '{' || c == '[') {
            stack.push_back(c == '{' ? '}' : ']');
        } else if (c == '}' || c == ']') {
            if (stack.empty() || stack.back() != c) {
                return std::string_view::npos;
            }
            stack.pop_back();
            if (stack.empty()) {
                return i + 1;
            }
        }
    }
    return std::string_view::npos;
}

std::optional<nlohmann::json> parse_quiet(std::string_view text) {
    auto json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        return std::nullopt;
    }
    return json;
}

std::string request_field(const fs::path& dir, const std::string& task, const char* field) {
    auto loaded = read_json_file(dir / (task + ".request.json"));
    return loaded ? loaded->value(field, "") : std::string();
}

// The hash of the request the current package belongs to, "" when there is none.
std::string current_hash(const fs::path& dir, const std::string& task) {
    return request_field(dir, task, "hash");
}

}  // namespace

fs::path manual_dir(const Paths& paths, const std::string& project) {
    return paths.project_dir(project) / "manual";
}

nlohmann::json to_json(const ManualTask& task) {
    static constexpr std::array kStates = {"menunggu", "terjawab", "dilewati"};
    return {{"task", task.task},
            {"status", kStates.at(static_cast<std::size_t>(task.state))},
            {"updated_at", task.updated_at},
            {"prompt", task.prompt},
            {"problems", task.problems}};
}

Result<void> validate_task_name(std::string_view task) {
    const bool ok =
        !task.empty() && task.size() <= 64 &&  // NOLINT(readability-magic-numbers)
        std::ranges::all_of(
            task, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; }) &&
        task.front() != '-';
    if (!ok) {
        return make_error(ErrorCode::InvalidArgument, std::format("Nama tugas \"{}\" tidak valid.", task));
    }
    return {};
}

std::vector<ManualTask> list_manual_tasks(const Paths& paths, const std::string& project) {
    std::vector<ManualTask> tasks;
    const auto dir = manual_dir(paths, project);
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        const auto name = entry.path().filename().string();
        if (!name.ends_with(kPromptSuffix)) {
            continue;
        }
        ManualTask task;
        task.task = name.substr(0, name.size() - kPromptSuffix.size());
        if (!validate_task_name(task.task)) {
            continue;
        }
        const auto hash = current_hash(dir, task.task);
        const auto answer = hash.empty() ? dir / (task.task + ".answer.json") : dir / "answers" / (hash + ".json");
        const auto skipped = dir / (task.task + ".skipped");
        task.prompt = request_field(dir, task.task, "prompt");
        if (fs::exists(answer, ec)) {
            task.state = ManualTaskState::Answered;
            task.updated_at = file_time(answer);
        } else if (fs::exists(skipped, ec)) {
            task.state = ManualTaskState::Skipped;
            task.updated_at = file_time(skipped);
        } else {
            task.updated_at = file_time(entry.path());
            task.problems = request_field(dir, task.task, "problems");
        }
        tasks.push_back(std::move(task));
    }
    std::ranges::sort(tasks, {}, &ManualTask::task);
    return tasks;
}

std::string waiting_instructions(const std::string& project, const ManualTask& task, const fs::path& package) {
    const std::string answer = "travelcut answer " + project + " " + task.task;
    std::string out;
    if (task.problems.empty()) {
        out = "⏸ Menunggu jawaban Claude untuk tugas " + task.task + ".\n";
    } else {
        out = "⏸ Jawaban Claude untuk tugas " + task.task + " sudah terbaca, tetapi perlu diperbaiki:\n\n" +
              task.problems + (task.problems.ends_with('\n') ? "" : "\n") +
              "\nPaket prompt BARU sudah berisi daftar ini. Jawaban lama tidak perlu dikirim lagi.\n";
    }
    out += "  1. Salin paket prompt ke chat Claude: " + answer + " --prompt\n     (atau buka " + package.string() +
           ")\n  2. Simpan seluruh jawaban " + (task.problems.empty() ? "" : "baru dari ") +
           "Claude ke file, lalu: " + answer + " jawaban.txt\n     Atau pakai model lokal saja: " + answer +
           " --lewati\n  3. Lanjutkan: travelcut run " + project +
           "\nDi browser: halaman Pipeline proyek ini, kartu \"Menunggu jawaban Claude\".\n";
    return out;
}

Result<std::string> manual_prompt(const Paths& paths, const std::string& project, const std::string& task) {
    if (auto valid = validate_task_name(task); !valid) {
        return tl::unexpected(valid.error());
    }
    auto text = read_all(manual_dir(paths, project) / (task + std::string(kPromptSuffix)));
    if (!text) {
        return make_error(ErrorCode::NotFound, "Tidak ada paket prompt untuk tugas " + task + " di proyek ini.");
    }
    return *text;
}

Result<nlohmann::json> extract_json(std::string_view text) {
    // 1. A fenced block, preferably marked json.
    for (const std::string_view fence : {"```json", "```JSON", "```"}) {
        const auto start = text.find(fence);
        if (start == std::string_view::npos) {
            continue;
        }
        const auto body_start = text.find('\n', start);
        const auto end = body_start == std::string_view::npos ? body_start : text.find("```", body_start);
        if (end == std::string_view::npos) {
            continue;
        }
        if (auto json = parse_quiet(text.substr(body_start + 1, end - body_start - 1))) {
            return *json;
        }
    }
    // 2. The first balanced object or array that parses.
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '{' && text[i] != '[') {
            continue;
        }
        const auto end = balanced_end(text, i);
        if (end == std::string_view::npos) {
            continue;
        }
        if (auto json = parse_quiet(text.substr(i, end - i))) {
            return *json;
        }
    }
    return make_error(ErrorCode::Parse,
                      "Jawaban tidak berisi JSON. Salin seluruh jawaban Claude, termasuk blok ```json, lalu tempel "
                      "lagi.");
}

Result<nlohmann::json> save_manual_answer(const Paths& paths, const std::string& project, const std::string& task,
                                          std::string_view pasted) {
    if (auto valid = validate_task_name(task); !valid) {
        return tl::unexpected(valid.error());
    }
    const auto dir = manual_dir(paths, project);
    std::error_code ec;
    if (!fs::exists(dir / (task + std::string(kPromptSuffix)), ec)) {
        return make_error(ErrorCode::NotFound, "Tidak ada tugas " + task + " yang menunggu jawaban di proyek ini.");
    }
    auto answer = extract_json(pasted);
    if (!answer) {
        return tl::unexpected(answer.error());
    }
    if (auto schema_text = read_all(dir / (task + ".schema.json"))) {
        const auto schema = parse_quiet(*schema_text);
        if (!schema) {
            return make_error(ErrorCode::Parse, "File schema tugas " + task + " rusak. Buat ulang paket prompt.");
        }
        const auto problems = schema_violations(*schema, *answer);
        if (!problems.empty()) {
            std::string detail;
            for (std::size_t i = 0; i < problems.size() && i < kMaxListedProblems; ++i) {
                detail += std::format("- {}: {}\n", problems[i].pointer.empty() ? "/" : problems[i].pointer,
                                      problems[i].message);
            }
            return make_error(ErrorCode::Validation,
                              std::format("Jawaban belum sesuai format ({} masalah). Minta Claude memperbaikinya "
                                          "dengan menyalin daftar masalah ini, lalu tempel lagi.",
                                          problems.size()),
                              detail);
        }
    }
    if (auto saved = write_json_file_atomic(dir / (task + ".answer.json"), *answer); !saved) {
        return tl::unexpected(saved.error());
    }
    if (const auto hash = current_hash(dir, task); !hash.empty()) {
        fs::create_directories(dir / "answers", ec);
        if (auto saved = write_json_file_atomic(dir / "answers" / (hash + ".json"), *answer); !saved) {
            return tl::unexpected(saved.error());
        }
    }
    fs::remove(dir / (task + ".skipped"), ec);
    return *answer;
}

Result<void> skip_manual_task(const Paths& paths, const std::string& project, const std::string& task) {
    if (auto valid = validate_task_name(task); !valid) {
        return tl::unexpected(valid.error());
    }
    const auto dir = manual_dir(paths, project);
    std::error_code ec;
    if (!fs::exists(dir / (task + std::string(kPromptSuffix)), ec)) {
        return make_error(ErrorCode::NotFound, "Tidak ada tugas " + task + " yang menunggu jawaban di proyek ini.");
    }
    std::ofstream marker(dir / (task + ".skipped"));
    marker << now_iso8601_utc() << "\n";
    if (!marker) {
        return make_error(ErrorCode::Io, "Pilihan lewati untuk tugas " + task + " tidak tersimpan.");
    }
    return {};
}

Result<void> reopen_manual_task(const Paths& paths, const std::string& project, const std::string& task) {
    if (auto valid = validate_task_name(task); !valid) {
        return tl::unexpected(valid.error());
    }
    const auto dir = manual_dir(paths, project);
    std::error_code ec;
    if (!fs::exists(dir / (task + std::string(kPromptSuffix)), ec)) {
        return make_error(ErrorCode::NotFound, "Tidak ada tugas " + task + " di proyek ini.");
    }
    fs::remove(dir / (task + ".skipped"), ec);
    if (ec) {
        return make_error(ErrorCode::Io, "Pilihan lewati untuk tugas " + task + " tidak bisa dihapus.", ec.message());
    }
    return {};
}

}  // namespace tc
