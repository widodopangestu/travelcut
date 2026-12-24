#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "stages/IStage.hpp"

namespace tc {

struct RunOptions {
    std::optional<std::string> from;  // re-run from this stage even if it is complete
    std::optional<std::string> to;    // stop after this stage
};

struct RunSummary {
    std::vector<std::string> ran;
    std::vector<std::string> skipped;
};

// Runs stages in order, skips completed ones (unless --from), honours cancellation and
// records each stage's duration in work/<project>/worklog.json.
class StageRunner {
public:
    explicit StageRunner(std::vector<std::unique_ptr<IStage>> stages);

    [[nodiscard]] std::vector<std::string> stage_names() const;
    Result<RunSummary> run(StageContext& ctx, const RunOptions& options);

private:
    [[nodiscard]] Result<std::size_t> index_of(const std::string& name) const;
    static void record(const StageContext& ctx, const std::string& stage, const std::string& started_at, double seconds,
                       const Error* error);

    std::vector<std::unique_ptr<IStage>> stages_;
};

}  // namespace tc
