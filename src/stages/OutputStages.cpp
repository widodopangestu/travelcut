#include "stages/OutputStages.hpp"

#include <algorithm>
#include <format>

#include "core/ProjectStore.hpp"

namespace tc {

namespace {
constexpr double kFull = 100.0;
}  // namespace

Result<std::vector<VideoOutput>> select_outputs(const Paths& paths, const std::string& project,
                                                const std::string& requested) {
    auto owner = load_project(paths, project);
    if (!owner) {
        return tl::unexpected(owner.error());
    }
    auto all = project_outputs(paths, *owner);
    if (!all || requested.empty()) {
        return all;
    }
    std::vector<VideoOutput> chosen;
    std::ranges::copy_if(*all, std::back_inserter(chosen),
                         [&](const VideoOutput& o) { return o.id == requested || o.format == requested; });
    if (chosen.empty()) {
        std::string known;
        for (const auto& o : *all) {
            known += (known.empty() ? "" : ", ") + o.id;
        }
        return make_error(ErrorCode::NotFound, "Proyek " + project + " tidak membuat video \"" + requested +
                                                   "\". Pilihan: " + known +
                                                   ". Tambahkan format lewat halaman proyek atau project.json.");
    }
    return chosen;
}

std::string output_label(const Paths& paths, const VideoOutput& output) {
    const auto format = load_format(paths, output.format);
    const std::string name = format ? format->name : output.format;
    return output.index > 0 ? std::format("{} {}", name, output.index) : name;
}

bool PerOutputStage::is_complete(const StageContext& ctx) const {
    auto units = make_(ctx);
    return units && !units->empty() &&
           std::ranges::all_of(*units, [&](const Unit& u) { return u.stage->is_complete(ctx); });
}

Result<void> PerOutputStage::run(StageContext& ctx) {
    auto units = make_(ctx);
    if (!units) {
        return tl::unexpected(units.error());
    }
    const auto count = static_cast<double>(units->size());
    for (std::size_t i = 0; i < units->size(); ++i) {
        auto& unit = (*units)[i];
        // --from <step> starts every output of the step over; otherwise finished ones are kept.
        if (!ctx.fresh && unit.stage->is_complete(ctx)) {
            continue;
        }
        if (ctx.stop.stop_requested()) {
            return make_error(ErrorCode::Cancelled, "Dibatalkan.");
        }
        const auto progress = [&, i](const StageProgress& p) {
            if (!ctx.progress) {
                return;
            }
            StageProgress mapped = p;
            mapped.stage = name_;
            mapped.percent = (static_cast<double>(i) + p.percent / kFull) / count * kFull;
            if (units->size() > 1 && !unit.label.empty()) {
                mapped.message = unit.label + ": " + p.message;
            }
            ctx.progress(mapped);
        };
        StageContext child{ctx.paths, ctx.config, ctx.project, ctx.log, progress, ctx.stop, ctx.fresh};
        if (auto done = unit.stage->run(child); !done) {
            if (units->size() > 1 && !unit.label.empty() && done.error().code != ErrorCode::Cancelled) {
                auto e = done.error();
                e.message = unit.label + ": " + e.message;
                return tl::unexpected(e);
            }
            return done;
        }
    }
    return {};
}

}  // namespace tc
