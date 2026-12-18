#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/Config.hpp"
#include "core/Paths.hpp"

namespace tc::cli {

struct NewArgs {
    std::string project;
    std::vector<std::string> inputs;
    std::string name;
    std::string format{"panduan_keluarga"};
    std::string theme{"lainnya"};
    bool casual{false};
};

struct RunArgs {
    std::string project;
    std::string from;
    std::string to;
};

struct ClockArgs {
    std::string project;
    std::vector<std::string> set;    // "<perangkat>=<selisih>"
    std::vector<std::string> match;  // two items "<klip>@<detik>"
};

// Each returns the process exit code (0 ok, 1 problem).
int cmd_new(const Paths& paths, const NewArgs& args);
int cmd_run(const Paths& paths, const Config& config, const RunArgs& args, bool verbose);
int cmd_clock(const Paths& paths, const ClockArgs& args);

// Names of the pipeline stages available in this version, in order.
std::vector<std::string> pipeline_stage_names();

}  // namespace tc::cli
