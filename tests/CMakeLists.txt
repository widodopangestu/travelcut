find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(travelcut_unit_tests
  unit/test_config.cpp
  unit/test_diagnose.cpp
  unit/test_doctor.cpp
  unit/test_document.cpp
  unit/test_logging.cpp
  unit/test_models.cpp
  unit/test_paths.cpp
  unit/test_redact.cpp
  unit/test_schema.cpp
  unit/test_stage_runner.cpp
  unit/test_yaml.cpp
  unit/test_zip.cpp)
target_include_directories(travelcut_unit_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(travelcut_unit_tests PRIVATE travelcut_core Catch2::Catch2WithMain)
target_compile_definitions(travelcut_unit_tests PRIVATE
  TC_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
travelcut_configure_target(travelcut_unit_tests)
catch_discover_tests(travelcut_unit_tests TEST_PREFIX "unit: " PROPERTIES LABELS unit)

add_executable(travelcut_integration_tests
  integration/test_doctor_real.cpp
  integration/test_process_runner.cpp)
target_include_directories(travelcut_integration_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(travelcut_integration_tests PRIVATE travelcut_core Catch2::Catch2WithMain)
target_compile_definitions(travelcut_integration_tests PRIVATE
  TC_CMAKE_COMMAND="${CMAKE_COMMAND}")
travelcut_configure_target(travelcut_integration_tests)
catch_discover_tests(travelcut_integration_tests TEST_PREFIX "integration: " PROPERTIES LABELS integration)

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
