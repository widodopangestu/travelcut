#include "app/AiFeedback.hpp"

#include <algorithm>
#include <atomic>
#include <format>

#include "core/Document.hpp"
#include "core/Embedded.hpp"
#include "core/ProjectStore.hpp"
#include "core/TimeUtil.hpp"

namespace fs = std::filesystem;

namespace tc {

namespace {

constexpr std::size_t kMaxNote = 2000;

std::string new_id(std::string_view prefix) {
    static std::atomic<unsigned> counter{0};
    std::string stamp;
    for (const char c : now_iso8601_utc()) {
        if (c >= '0' && c <= '9') {
            stamp += c;
        }
    }
    return std::format("{}-{}-{}", prefix, stamp, ++counter);
}

Result<void> check_prompt(const std::string& prompt) {
    const auto names = prompt_names();
    if (std::ranges::find(names, prompt) == names.end()) {
        std::string list;
        for (const auto& n : names) {
            list += (list.empty() ? "" : ", ") + n;
        }
        return make_error(ErrorCode::NotFound, std::format("Prompt \"{}\" tidak ada. Pilihan: {}.", prompt, list));
    }
    return {};
}

fs::path fewshot_file(const Paths& paths, const std::string& prompt) {
    return paths.fewshot_dir() / (prompt + ".json");
}

}  // namespace

std::vector<std::string> prompt_names() {
    std::vector<std::string> names;
    for (const auto& file : embedded::prompt_files()) {
        const std::string path(file.path);
        if (path.ends_with(".md") && path.find('/') == std::string::npos) {
            names.push_back(path.substr(0, path.size() - 3));
        }
    }
    std::ranges::sort(names);
    return names;
}

Result<models::FeedbackList> load_feedback(const Paths& paths, const std::string& project) {
    if (auto p = load_project(paths, project); !p) {
        return tl::unexpected(p.error());
    }
    auto list = load_document<models::FeedbackList>(
        paths.project_file(project, models::DocumentTraits<models::FeedbackList>::file_name));
    if (!list && list.error().code == ErrorCode::NotFound) {
        return models::FeedbackList{};
    }
    return list;
}

Result<models::FeedbackEntry> add_feedback(const Paths& paths, const std::string& project,
                                           models::FeedbackEntry entry) {
    auto list = load_feedback(paths, project);
    if (!list) {
        return tl::unexpected(list.error());
    }
    if (entry.note.size() > kMaxNote) {
        return make_error(ErrorCode::InvalidArgument, "Catatan terlalu panjang (maksimal 2000 karakter).");
    }
    entry.id = new_id("fb");
    entry.created_at = now_iso8601_utc();
    list->items.push_back(entry);
    const auto file = paths.project_file(project, models::DocumentTraits<models::FeedbackList>::file_name);
    if (auto saved = save_document(file, *list); !saved) {
        return tl::unexpected(saved.error());
    }
    return entry;
}

Result<models::FewShotSet> load_fewshot(const Paths& paths, const std::string& prompt) {
    if (auto ok = check_prompt(prompt); !ok) {
        return tl::unexpected(ok.error());
    }
    auto set = load_document<models::FewShotSet>(fewshot_file(paths, prompt));
    if (!set && set.error().code == ErrorCode::NotFound) {
        models::FewShotSet empty;
        empty.prompt = prompt;
        return empty;
    }
    return set;
}

Result<models::FewShotExample> add_fewshot(const Paths& paths, const std::string& prompt,
                                           models::FewShotExample example) {
    auto set = load_fewshot(paths, prompt);
    if (!set) {
        return tl::unexpected(set.error());
    }
    if (set->examples.size() >= models::kMaxFewShot) {
        return make_error(
            ErrorCode::Conflict,
            std::format("Sudah ada {} contoh untuk prompt {}. Hapus satu contoh dulu.", models::kMaxFewShot, prompt));
    }
    if (!example.output.is_object() && !example.output.is_array()) {
        return make_error(ErrorCode::InvalidArgument, "Contoh harus berupa hasil AI dalam bentuk JSON.");
    }
    if (example.note.size() > kMaxNote) {
        return make_error(ErrorCode::InvalidArgument, "Catatan terlalu panjang (maksimal 2000 karakter).");
    }
    example.id = new_id("ex");
    example.added_at = now_iso8601_utc();
    set->examples.push_back(example);
    if (auto saved = save_document(fewshot_file(paths, prompt), *set); !saved) {
        return tl::unexpected(saved.error());
    }
    return example;
}

Result<void> remove_fewshot(const Paths& paths, const std::string& prompt, const std::string& id) {
    auto set = load_fewshot(paths, prompt);
    if (!set) {
        return tl::unexpected(set.error());
    }
    if (std::erase_if(set->examples, [&](const auto& e) { return e.id == id; }) == 0) {
        return make_error(ErrorCode::NotFound, "Contoh " + id + " tidak ditemukan.");
    }
    return save_document(fewshot_file(paths, prompt), *set);
}

Result<models::EvalHistory> load_eval_history(const Paths& paths) {
    auto history = load_document<models::EvalHistory>(paths.eval_history_file());
    if (!history && history.error().code == ErrorCode::NotFound) {
        return models::EvalHistory{};
    }
    return history;
}

}  // namespace tc
