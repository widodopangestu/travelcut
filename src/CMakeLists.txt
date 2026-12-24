configure_file(core/Version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/core/Version.hpp" @ONLY)

add_library(travelcut_core STATIC
  core/Backup.cpp
  core/ClipOrder.cpp
  core/Config.cpp
  core/Diagnose.cpp
  core/Doctor.cpp
  core/Document.cpp
  core/Embedded.cpp
  core/FootageQuality.cpp
  core/Format.cpp
  core/MusicPicker.cpp
  core/FrameAnalysis.cpp
  core/Glossary.cpp
  core/JsonFile.cpp
  core/ImageSize.cpp
  core/Keyframes.cpp
  core/Logging.cpp
  core/Migration.cpp
  core/Models.cpp
  core/Paths.cpp
  core/PlanValidator.cpp
  core/ProjectStore.cpp
  core/Prompt.cpp
  core/Redact.cpp
  core/SceneDetector.cpp
  core/QualityChecker.cpp
  core/QualityStandard.cpp
  core/Schema.cpp
  core/Sha256.cpp
  core/Speech.cpp
  core/StoryInput.cpp
  core/Subtitles.cpp
  core/ThumbnailPicker.cpp
  core/ThumbnailReadability.cpp
  core/Timeline.cpp
  core/TimeUtil.cpp
  core/Yaml.cpp
  core/YoutubeText.cpp
  core/Zip.cpp
  services/CprHttpClient.cpp
  services/FFmpeg.cpp
  services/GpuScheduler.cpp
  services/Magick.cpp
  services/QualityProbe.cpp
  services/RenderArgs.cpp
  services/ReprocProcessRunner.cpp
  services/SystemProbe.cpp
  services/WhisperEngine.cpp
  services/llm/LlmCall.cpp
  services/llm/OllamaClient.cpp
  services/llm/OllamaProvider.cpp
  stages/AnalyzeStage.cpp
  stages/IngestStage.cpp
  stages/MusicStage.cpp
  stages/PlanStage.cpp
  stages/PublishStages.cpp
  stages/QualityStage.cpp
  stages/RenderStage.cpp
  stages/StageRunner.cpp
  stages/TranscribeStage.cpp)

travelcut_embed_dir(travelcut_core
  FUNCTION defaults_files
  DIR "${PROJECT_SOURCE_DIR}/defaults"
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_defaults.cpp")
travelcut_embed_dir(travelcut_core
  FUNCTION prompt_files
  DIR "${PROJECT_SOURCE_DIR}/prompts"
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_prompts.cpp")
travelcut_embed_dir(travelcut_core
  FUNCTION schema_files
  DIR "${PROJECT_SOURCE_DIR}/schemas"
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_schemas.cpp")

target_include_directories(travelcut_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}/generated")

target_link_libraries(travelcut_core
  PUBLIC
    nlohmann_json::nlohmann_json
    spdlog::spdlog
    tl::expected
  PRIVATE
    cpr::cpr
    nlohmann_json_schema_validator::validator
    opencv_core
    opencv_imgcodecs
    opencv_imgproc
    reproc++
    whisper
    yaml-cpp::yaml-cpp)

travelcut_configure_target(travelcut_core)

add_executable(travelcut cli/main.cpp cli/CliText.cpp cli/Commands.cpp)
target_link_libraries(travelcut PRIVATE travelcut_core CLI11::CLI11)
travelcut_configure_target(travelcut)
