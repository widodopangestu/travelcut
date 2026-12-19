#include "core/Models.hpp"

namespace tc::models {

std::string edit_plan_file(std::string_view format, bool ai_snapshot) {
    std::string name = "edit_plan.";
    name += format;
    name += ai_snapshot ? ".ai.json" : ".json";
    return name;
}

std::string render_info_file(std::string_view format, bool preview) {
    std::string name = "render.";
    name += format;
    name += preview ? ".preview.json" : ".json";
    return name;
}

std::string output_file_name(std::string_view file_name, std::string_view output, std::string_view main_output) {
    if (output == main_output) {
        return std::string(file_name);
    }
    const auto dot = file_name.rfind('.');
    std::string name(file_name.substr(0, dot));
    name += '.';
    name += output;
    name += file_name.substr(dot);
    return name;
}

}  // namespace tc::models
