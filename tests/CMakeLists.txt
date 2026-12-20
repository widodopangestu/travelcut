find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(travelcut_unit_tests
  unit/test_analyze_stage.cpp
  unit/test_api.cpp
  unit/test_api_studio.cpp
  unit/test_audio_color_brand.cpp
  unit/test_sample_project.cpp
  unit/test_shot_core.cpp
  unit/test_suncalc.cpp
  unit/test_shorts.cpp
  unit/test_format_theme.cpp
  unit/test_calendar.cpp
  unit/test_shot_stages.cpp
  unit/test_backup.cpp
  unit/test_clip_order.cpp
  unit/test_config.cpp
  unit/test_diagnose.cpp
  unit/test_doctor.cpp
  unit/test_document.cpp
  unit/test_ffmpeg.cpp
  unit/test_footage_quality.cpp
  unit/test_format.cpp
  unit/test_frame_analysis.cpp
  unit/test_glossary.cpp
  unit/test_gpu.cpp
  unit/test_ingest_stage.cpp
  unit/test_keyframes.cpp
  unit/test_logging.cpp
  unit/test_models.cpp
  unit/test_music.cpp
  unit/test_music_bank.cpp
  unit/test_paste_mode.cpp
  unit/test_ollama.cpp
  unit/test_paths.cpp
  unit/test_plan_stage.cpp
  unit/test_plan_validator.cpp
  unit/test_project_store.cpp
  unit/test_prompt.cpp
  unit/test_publish.cpp
  unit/test_quality.cpp
  unit/test_redact.cpp
  unit/test_render_args.cpp
  unit/test_schema.cpp
  unit/test_server_core.cpp
  unit/test_sha256.cpp
  unit/test_speech.cpp
  unit/test_stage_runner.cpp
  unit/test_story_input.cpp
  unit/test_subtitles.cpp
  unit/test_timeline.cpp
  unit/test_transcribe_stage.cpp
  unit/test_yaml.cpp
  unit/test_zip.cpp)
target_include_directories(travelcut_unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(travelcut_unit_tests PRIVATE travelcut_core Catch2::Catch2WithMain
  opencv_core opencv_imgcodecs opencv_imgproc)
target_compile_definitions(travelcut_unit_tests PRIVATE
  TC_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs"
  TC_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
  TC_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden")
travelcut_configure_target(travelcut_unit_tests)
catch_discover_tests(travelcut_unit_tests TEST_PREFIX "unit: " PROPERTIES LABELS unit)

add_executable(travelcut_integration_tests
  integration/test_doctor_real.cpp
  integration/test_analyze_real.cpp
  integration/test_ingest_real.cpp
  integration/test_process_runner.cpp
  integration/test_render_real.cpp)
target_include_directories(travelcut_integration_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(travelcut_integration_tests PRIVATE travelcut_core Catch2::Catch2WithMain
  opencv_core opencv_imgcodecs opencv_imgproc)
target_compile_definitions(travelcut_integration_tests PRIVATE
  TC_CMAKE_COMMAND="${CMAKE_COMMAND}"
  TC_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
  TC_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden")
travelcut_configure_target(travelcut_integration_tests)
catch_discover_tests(travelcut_integration_tests TEST_PREFIX "integration: " PROPERTIES LABELS integration)

find_package(cpr CONFIG REQUIRED)
add_executable(travelcut_server_tests integration/test_server_real.cpp)
target_include_directories(travelcut_server_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(travelcut_server_tests PRIVATE travelcut_core Catch2::Catch2WithMain cpr::cpr Drogon::Drogon reproc++)
target_compile_definitions(travelcut_server_tests PRIVATE
  TC_SERVER_BINARY="$<TARGET_FILE:travelcut-server>"
  TC_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden")
add_dependencies(travelcut_server_tests travelcut-server)
travelcut_configure_target(travelcut_server_tests)
catch_discover_tests(travelcut_server_tests TEST_PREFIX "integration: " PROPERTIES LABELS integration)

# CLI end-to-end checks and repository hygiene.
add_test(NAME "integration: cli help is Indonesian"
  COMMAND "${CMAKE_COMMAND}" -DTRAVELCUT=$<TARGET_FILE:travelcut> -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/cli_help.cmake")
set_tests_properties("integration: cli help is Indonesian" PROPERTIES LABELS integration)

find_program(BASH_PROGRAM bash)
find_program(GIT_PROGRAM git)
if(BASH_PROGRAM AND GIT_PROGRAM)
  add_test(NAME "integration: forbidden file checker"
    COMMAND "${BASH_PROGRAM}" "${CMAKE_CURRENT_SOURCE_DIR}/integration/forbidden_files_test.sh"
            "${PROJECT_SOURCE_DIR}/tools/check_forbidden_files.sh")
  set_tests_properties("integration: forbidden file checker" PROPERTIES LABELS integration)
endif()

# Real models and long media; run by hand with: ctest --preset linux-release -L slow
add_executable(travelcut_slow_tests slow/test_whisper_real.cpp)
target_include_directories(travelcut_slow_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(travelcut_slow_tests PRIVATE travelcut_core Catch2::Catch2WithMain)
travelcut_configure_target(travelcut_slow_tests)
catch_discover_tests(travelcut_slow_tests TEST_PREFIX "slow: " PROPERTIES LABELS slow SKIP_RETURN_CODE 4)

add_test(NAME "integration: cli new, run and clock"
  COMMAND "${CMAKE_COMMAND}" -DTRAVELCUT=$<TARGET_FILE:travelcut> -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cli_pipeline
          -P "${CMAKE_CURRENT_SOURCE_DIR}/integration/cli_pipeline.cmake")
set_tests_properties("integration: cli new, run and clock" PROPERTIES LABELS integration)
