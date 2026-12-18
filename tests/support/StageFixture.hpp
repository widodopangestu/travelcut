#pragma once

#include <memory>
#include <stop_token>
#include <vector>

#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

#include "core/Config.hpp"
#include "core/Paths.hpp"
#include "core/ProjectStore.hpp"
#include "stages/IStage.hpp"
#include "support/TestSupport.hpp"

namespace tc::test {

// A data folder with one project whose footage folder is <tmp>/footage.
struct StageFixture {
    TempDir dir;
    Paths paths{dir.path() / "data"};
    std::filesystem::path footage{dir.path() / "footage"};
    Config config;
    std::shared_ptr<spdlog::logger> log =
        std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::null_sink_mt>());
    std::stop_source stop;
    std::vector<StageProgress> progress;
    std::string project{"trip"};

    StageFixture() {
        (void)paths.ensure_layout();
        (void)paths.install_defaults(embedded::defaults_files());
        std::filesystem::create_directories(footage);
        NewProjectOptions options;
        options.id = project;
        options.input_dirs = {footage};
        (void)create_project(paths, options);
    }

    StageContext ctx() {
        return StageContext{
            paths, config, project, *log, [this](const StageProgress& p) { progress.push_back(p); }, stop.get_token()};
    }

    [[nodiscard]] std::filesystem::path project_dir() const { return paths.project_dir(project); }
};

}  // namespace tc::test
