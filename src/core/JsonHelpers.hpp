#pragma once

#include <optional>

#include <nlohmann/json.hpp>

// Field-wise JSON (de)serialization used by every data model.
// - Absent std::optional values are omitted instead of written as null.
// - Missing keys keep the member's default; the JSON schema decides what is required.

namespace tc::json_detail {

template <class T>
void put(nlohmann::json& j, const char* key, const T& value) {
    j[key] = value;
}

template <class T>
void put(nlohmann::json& j, const char* key, const std::optional<T>& value) {
    if (value) {
        j[key] = *value;
    }
}

template <class T>
void get(const nlohmann::json& j, const char* key, T& value) {
    if (const auto it = j.find(key); it != j.end() && !it->is_null()) {
        it->get_to(value);
    }
}

template <class T>
void get(const nlohmann::json& j, const char* key, std::optional<T>& value) {
    if (const auto it = j.find(key); it != j.end() && !it->is_null()) {
        value = it->template get<T>();
    } else {
        value.reset();
    }
}

}  // namespace tc::json_detail

#define TC_JSON_PUT_FIELD(field) ::tc::json_detail::put(j, #field, t.field);
#define TC_JSON_GET_FIELD(field) ::tc::json_detail::get(j, #field, t.field);

// Defines to_json/from_json for a struct, keyed by member name.
#define TC_DEFINE_JSON(Type, ...)                                                 \
    inline void to_json(nlohmann::json& j, const Type& t) {                       \
        j = nlohmann::json::object();                                             \
        NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(TC_JSON_PUT_FIELD, __VA_ARGS__)) \
    }                                                                             \
    inline void from_json(const nlohmann::json& j, Type& t) {                     \
        NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(TC_JSON_GET_FIELD, __VA_ARGS__)) \
    }
