#include "core/Models.hpp"

namespace tc::models {

std::string edit_plan_file(std::string_view format, bool ai_snapshot) {
    std::string name = "edit_plan.";
    name += format;
    name += ai_snapshot ? ".ai.json" : ".json";
    return name;
}

}  // namespace tc::models
