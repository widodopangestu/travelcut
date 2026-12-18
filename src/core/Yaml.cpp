#include "core/Yaml.hpp"

#include <charconv>
#include <string>

#include <yaml-cpp/yaml.h>

namespace tc {

namespace {

nlohmann::json scalar_to_json(const YAML::Node& node) {
    const std::string& value = node.Scalar();
    // yaml-cpp tags quoted/explicit scalars with "!"; only plain scalars are type-resolved.
    if (node.Tag() == "!") {
        return value;
    }
    if (value.empty() || value == "~" || value == "null" || value == "Null" || value == "NULL") {
        return nullptr;
    }
    if (value == "true" || value == "True" || value == "TRUE") {
        return true;
    }
    if (value == "false" || value == "False" || value == "FALSE") {
        return false;
    }
    const char* first = value.data();
    const char* last = value.data() + value.size();  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    std::int64_t integer = 0;
    if (auto [ptr, ec] = std::from_chars(first, last, integer); ec == std::errc{} && ptr == last) {
        return integer;
    }
    double real = 0.0;
    if (auto [ptr, ec] = std::from_chars(first, last, real); ec == std::errc{} && ptr == last) {
        return real;
    }
    return value;
}

nlohmann::json node_to_json(const YAML::Node& node) {
    switch (node.Type()) {
    case YAML::NodeType::Null:
    case YAML::NodeType::Undefined:
        return nullptr;
    case YAML::NodeType::Scalar:
        return scalar_to_json(node);
    case YAML::NodeType::Sequence: {
        auto array = nlohmann::json::array();
        for (const auto& item : node) {
            array.push_back(node_to_json(item));
        }
        return array;
    }
    case YAML::NodeType::Map: {
        auto object = nlohmann::json::object();
        for (const auto& item : node) {
            object[item.first.as<std::string>()] = node_to_json(item.second);
        }
        return object;
    }
    }
    return nullptr;
}

}  // namespace

Result<nlohmann::json> yaml_to_json(std::string_view yaml_text, std::string_view label) {
    try {
        const YAML::Node root = YAML::Load(std::string(yaml_text));
        auto json = node_to_json(root);
        if (json.is_null()) {
            json = nlohmann::json::object();  // an empty file means "use the defaults"
        }
        return json;
    } catch (const YAML::Exception& e) {
        return make_error(ErrorCode::Parse,
                          std::string(label) + " tidak bisa dibaca di baris " + std::to_string(e.mark.line + 1) +
                              ". Periksa indentasi (pakai spasi, bukan tab) dan tanda titik dua.",
                          e.what());
    }
}

void deep_merge(nlohmann::json& base, const nlohmann::json& overlay) {
    if (!base.is_object() || !overlay.is_object()) {
        base = overlay;
        return;
    }
    for (const auto& [key, value] : overlay.items()) {
        if (base.contains(key) && base[key].is_object() && value.is_object()) {
            deep_merge(base[key], value);
        } else {
            base[key] = value;
        }
    }
}

namespace {

void emit_json(YAML::Emitter& out, const nlohmann::json& value) {
    if (value.is_object()) {
        out << YAML::BeginMap;
        for (const auto& [key, item] : value.items()) {
            out << YAML::Key << key << YAML::Value;
            emit_json(out, item);
        }
        out << YAML::EndMap;
    } else if (value.is_array()) {
        out << YAML::BeginSeq;
        for (const auto& item : value) {
            emit_json(out, item);
        }
        out << YAML::EndSeq;
    } else if (value.is_string()) {
        const auto& text = value.get_ref<const std::string&>();
        // Plain scalars that look like null/bool/number would change type when read back.
        const auto reread = scalar_to_json(YAML::Node(text));
        if (!reread.is_string() || text.empty()) {
            out << YAML::DoubleQuoted << text;
        } else {
            out << text;
        }
    } else if (value.is_boolean()) {
        out << (value.get<bool>() ? "true" : "false");
    } else if (value.is_null()) {
        out << YAML::Null;
    } else {
        out << value.dump();
    }
}

}  // namespace

std::string json_to_yaml(const nlohmann::json& value) {
    YAML::Emitter out;
    out.SetIndent(2);
    emit_json(out, value);
    return std::string(out.c_str()) + "\n";
}

}  // namespace tc
