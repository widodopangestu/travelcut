#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/SampleProject.hpp"
#include "core/ProjectStore.hpp"
#include "support/TestSupport.hpp"

using namespace tc;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

TEST_CASE("sample clip ffmpeg arguments (golden)", "[sample]") {
    const ToolsConfig tools;
    CHECK(test::golden_mismatch("sample_clip", sample_clip_args(tools, sample_clips().front(), "/data/contoh/a.mp4"))
              .empty());
    CHECK(sample_clips().size() == 3);
}

TEST_CASE("the example project uses synthetic clips and is made once", "[sample]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data");
    test::FakeProcessRunner process;
    process.handler = [](const std::vector<std::string>& argv) -> std::optional<Result<ProcessResult>> {
        test::write_file(argv.back(), "video");  // ffmpeg writes the output file
        return Result<ProcessResult>(ProcessResult{0, "", ""});
    };
    auto project = create_sample_project(paths, process, ToolsConfig{});
    REQUIRE(project.has_value());
    CHECK(project->id == kSampleProjectId);
    CHECK(project->theme == models::Theme::Beach);
    CHECK(project->trip_type == models::TripType::Casual);
    REQUIRE(project->input_dirs.size() == 1);
    CHECK(fs::path(project->input_dirs[0]) == sample_footage_dir(paths));
    CHECK(process.calls.size() == 3);
    for (const auto& clip : sample_clips()) {
        CHECK(fs::exists(sample_footage_dir(paths) / clip.file));
    }
    CHECK(fs::exists(paths.project_file(kSampleProjectId, "project.json")));

    // Second time: the existing project is returned, nothing is generated again.
    auto again = create_sample_project(paths, process, ToolsConfig{});
    REQUIRE(again.has_value());
    CHECK(again->id == kSampleProjectId);
    CHECK(process.calls.size() == 3);
}

TEST_CASE("example project errors and the samples folder", "[sample]") {
    test::TempDir dir;
    const Paths paths(dir.path() / "data");
    test::FakeProcessRunner failing;
    failing.handler = [](const std::vector<std::string>&) -> std::optional<Result<ProcessResult>> {
        return Result<ProcessResult>(ProcessResult{1, "", "Unknown encoder libx264"});
    };
    auto broken = create_sample_project(paths, failing, ToolsConfig{});
    REQUIRE_FALSE(broken.has_value());
    CHECK_THAT(broken.error().message, ContainsSubstring("Cek sistem"));
    CHECK(broken.error().detail == "Unknown encoder libx264");
    CHECK_FALSE(fs::exists(paths.project_file(kSampleProjectId, "project.json")));

    // samples/ with a video -> found; the project points at it and nothing is generated.
    CHECK_FALSE(find_samples_dir(dir.path()).has_value());
    test::write_file(dir.path() / "samples" / "catatan.txt", "bukan video");
    CHECK_FALSE(find_samples_dir(dir.path()).has_value());
    test::write_file(dir.path() / "samples" / "VID_0001.MP4", "video");
    const auto samples = find_samples_dir(dir.path());
    REQUIRE(samples.has_value());
    test::FakeProcessRunner unused;
    auto project = create_sample_project(paths, unused, ToolsConfig{}, samples);
    REQUIRE(project.has_value());
    CHECK(project->id == kSamplesProjectId);
    CHECK(fs::path(project->input_dirs[0]) == *samples);
    CHECK(unused.calls.empty());
}
