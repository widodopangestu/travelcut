#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/Format.hpp"
#include "stages/IStage.hpp"

namespace tc {

// The outputs a request is about. `requested` empty: every output of the project (main first);
// a format id with several outputs ("shorts"): all of them; otherwise that one output.
// NotFound when the project does not make the requested format.
Result<std::vector<VideoOutput>> select_outputs(const Paths& paths, const std::string& project,
                                                const std::string& requested);

// "Shorts 2" or the format's name, for progress messages.
std::string output_label(const Paths& paths, const VideoOutput& output);

// One pipeline step done once per video output: the long video and every Short. It keeps the
// step's name (plan, music, render, check), resumes per output and reports progress across all
// of them. `make` builds the per-output stages; it is called again for every check because the
// project's outputs can change between runs.
class PerOutputStage final : public IStage {
public:
    struct Unit {
        std::string label;  // shown in progress messages when there is more than one unit
        std::unique_ptr<IStage> stage;
    };
    using Factory = std::function<Result<std::vector<Unit>>(const StageContext&)>;

    PerOutputStage(std::string name, Factory make) : name_(std::move(name)), make_(std::move(make)) {}

    [[nodiscard]] std::string_view name() const override { return name_; }
    [[nodiscard]] bool is_complete(const StageContext& ctx) const override;
    Result<void> run(StageContext& ctx) override;

private:
    std::string name_;
    Factory make_;
};

}  // namespace tc
