#include "core/Prompt.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>

namespace tc {

namespace {

std::string trim(std::string_view s) {
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b])) != 0) {
        ++b;
    }
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])) != 0) {
        --e;
    }
    return std::string(s.substr(b, e - b));
}

std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

Error prompt_error(std::string_view label, const std::string& what) {
    return Error{ErrorCode::Internal, "Prompt " + std::string(label) + " rusak: " + what + ".", std::string(label)};
}

}  // namespace

Result<Prompt> parse_prompt(std::string_view text, std::string_view label) {
    std::istringstream in{std::string(text)};
    std::string line;
    if (!std::getline(in, line) || trim(line) != "---") {
        return tl::unexpected(prompt_error(label, "baris pertama harus ---"));
    }
    Prompt prompt;
    bool closed = false;
    while (std::getline(in, line)) {
        if (trim(line) == "---") {
            closed = true;
            break;
        }
        const auto colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const auto key = trim(std::string_view(line).substr(0, colon));
        const auto value = trim(std::string_view(line).substr(colon + 1));
        if (key == "name") {
            prompt.name = value;
        } else if (key == "version") {
            auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), prompt.version);  // NOLINT
            if (ec != std::errc{} || prompt.version < 1) {
                return tl::unexpected(prompt_error(label, "version harus angka >= 1"));
            }
        } else if (key == "schema") {
            prompt.schema = value;
        }
    }
    if (!closed || prompt.name.empty() || prompt.version < 1) {
        return tl::unexpected(prompt_error(label, "front matter harus berisi name dan version"));
    }
    std::string* section = nullptr;
    while (std::getline(in, line)) {
        const auto heading = lower(trim(line));
        if (heading == "# system") {
            section = &prompt.system;
            continue;
        }
        if (heading == "# user") {
            section = &prompt.user;
            continue;
        }
        if (section != nullptr) {
            *section += line + "\n";
        }
    }
    prompt.system = trim(prompt.system);
    prompt.user = trim(prompt.user);
    if (prompt.user.empty()) {
        return tl::unexpected(prompt_error(label, "bagian # User kosong"));
    }
    return prompt;
}

Result<Prompt> load_prompt(std::string_view name, std::span<const EmbeddedFile> files) {
    const std::string file = std::string(name) + ".md";
    const auto text = find_embedded(files, file);
    if (!text) {
        return make_error(ErrorCode::Internal, "Prompt " + file + " tidak ditemukan.", file);
    }
    return parse_prompt(*text, file);
}

Result<std::string> fill_template(std::string_view text, const std::map<std::string, std::string>& values) {
    std::string out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const auto open = text.find("{{", pos);
        if (open == std::string_view::npos) {
            out.append(text.substr(pos));
            break;
        }
        const auto close = text.find("}}", open + 2);
        if (close == std::string_view::npos) {
            return make_error(ErrorCode::Internal, R"(Template prompt tidak lengkap: "{{" tanpa "}}".)");
        }
        out.append(text.substr(pos, open - pos));
        const auto key = trim(text.substr(open + 2, close - open - 2));
        const auto it = values.find(key);
        if (it == values.end()) {
            return make_error(ErrorCode::Internal, "Nilai untuk {{" + key + "}} di prompt belum diisi.", key);
        }
        out += it->second;
        pos = close + 2;
    }
    return out;
}

}  // namespace tc
