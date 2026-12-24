configure_file(core/Version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/core/Version.hpp" @ONLY)

add_library(travelcut_core STATIC
  app/AiFeedback.cpp
  app/SampleProject.cpp
  app/Api.cpp
  app/JobExecutor.cpp
  app/ShotJobs.cpp
  app/TripData.cpp
  app/ContentCalendar.cpp
  app/MusicBank.cpp
  app/MusicJobs.cpp
  app/NarrationService.cpp
  app/JobManager.cpp
  services/llm/ManualTasks.cpp
  services/llm/ManualProvider.cpp
  app/Pipeline.cpp
  app/Projects.cpp
  app/ServerSecurity.cpp
  core/Backup.cpp
  core/ClipOrder.cpp
  core/Config.cpp
  core/Diagnose.cpp
  core/Doctor.cpp
  core/Document.cpp
  core/Embedded.cpp
  core/FileLock.cpp
  core/FootageQuality.cpp
  core/Format.cpp
  core/MusicCatalog.cpp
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
  core/QrCode.cpp
  core/QualityChecker.cpp
  core/QualityStandard.cpp
  core/Schema.cpp
  core/Sha256.cpp
  core/ShotEvaluation.cpp
  core/ShotListRules.cpp
  core/ShotSync.cpp
  core/Cards.cpp
  core/AudioAnalysis.cpp
  core/Anonymizer.cpp
  core/Brand.cpp
  core/ColorMatch.cpp
  core/Narration.cpp
  core/Calendar.cpp
  core/WorkTime.cpp
  core/CropPath.cpp
  core/ShortsPlanner.cpp
  core/ShotTemplate.cpp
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
  services/NarrationAudio.cpp
  services/GpuScheduler.cpp
  services/LocalCa.cpp
  services/Magick.cpp
  services/Network.cpp
  services/PersonDetector.cpp
  services/QualityProbe.cpp
  services/RenderArgs.cpp
  services/SunCalc.cpp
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
  stages/OutputStages.cpp
  stages/ShortsPlanStage.cpp
  stages/ShotStages.cpp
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
    opencv_dnn
    opencv_imgcodecs
    opencv_imgproc
    OpenSSL::Crypto
    reproc++
    unofficial::nayuki-qr-code-generator::nayuki-qr-code-generator
    whisper
    yaml-cpp::yaml-cpp)

if(WIN32)
  target_link_libraries(travelcut_core PRIVATE iphlpapi ws2_32)
endif()

travelcut_configure_target(travelcut_core)

add_executable(travelcut cli/main.cpp cli/CliText.cpp cli/Commands.cpp)
target_link_libraries(travelcut PRIVATE travelcut_core CLI11::CLI11)
travelcut_configure_target(travelcut)

add_executable(travelcut-server server/main.cpp server/Server.cpp cli/CliText.cpp)
target_link_libraries(travelcut-server PRIVATE travelcut_core CLI11::CLI11 Drogon::Drogon)
if(EMBED_WEB)
  if(NOT EXISTS "${PROJECT_SOURCE_DIR}/web/dist/index.html")
    message(FATAL_ERROR "EMBED_WEB=ON butuh hasil build frontend di web/dist. Jalankan dulu: cd web && npm ci && npm run build")
  endif()
  travelcut_embed_dir(travelcut-server
    FUNCTION web_files
    DIR "${PROJECT_SOURCE_DIR}/web/dist"
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_web.cpp")
  target_compile_definitions(travelcut-server PRIVATE TRAVELCUT_EMBED_WEB=1)
endif()
travelcut_configure_target(travelcut-server)
