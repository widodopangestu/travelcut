#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/Config.hpp"
#include "core/Paths.hpp"
#include "services/HttpClient.hpp"
#include "services/ProcessRunner.hpp"
#include "services/SystemProbe.hpp"

namespace tc {

// Green / yellow / red, matching the colours used everywhere in TravelCut.
enum class CheckLevel { Ok, Warn, Fail };

struct DoctorCheck {
    std::string id;     // stable identifier, e.g. "ffmpeg"
    std::string title;  // Indonesian label
    CheckLevel level{CheckLevel::Ok};
    std::string detail;  // what was found
    std::string fix;     // what to do (empty when Ok)
};

struct DoctorReport {
    std::vector<DoctorCheck> checks;

    [[nodiscard]] bool has_failures() const;
    [[nodiscard]] const DoctorCheck* find(const std::string& id) const;
    [[nodiscard]] nlohmann::json to_json() const;
    [[nodiscard]] std::string to_text(bool color) const;
};

struct DoctorDeps {
    IProcessRunner& process;
    IHttpClient& http;
    const ISystemProbe& system;
};

// Checks that everything TravelCut needs is installed and usable. Never throws; every
// problem becomes a check with an Indonesian explanation and a fix.
DoctorReport run_doctor(const Config& config, const Paths& paths, DoctorDeps deps);

}  // namespace tc
