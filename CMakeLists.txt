cmake_minimum_required(VERSION 3.24)

project(travelcut
  VERSION 0.1.0
  DESCRIPTION "Editor video otomatis untuk channel YouTube liburan keluarga"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TRAVELCUT_BUILD_TESTS "Build tests" ON)
option(TRAVELCUT_SANITIZERS "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(TRAVELCUT_COVERAGE "Build with gcov coverage instrumentation" OFF)
option(TRAVELCUT_WERROR "Treat compiler warnings as errors" OFF)
option(EMBED_WEB "Embed the frontend build (web/dist) into travelcut-server" OFF)

# Frontend (web/): `cmake --build --preset linux-release --target web` runs npm ci + npm run build.
# Not part of ALL, so building the C++ side never needs Node.
find_program(TRAVELCUT_NPM npm)
if(TRAVELCUT_NPM)
  add_custom_target(web
    COMMAND "${TRAVELCUT_NPM}" ci --no-audit --no-fund
    COMMAND "${TRAVELCUT_NPM}" run build
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/web"
    COMMENT "Membangun frontend ke web/dist"
    USES_TERMINAL VERBATIM)
  add_custom_target(web-check
    COMMAND "${TRAVELCUT_NPM}" run lint
    COMMAND "${TRAVELCUT_NPM}" run typecheck
    COMMAND "${TRAVELCUT_NPM}" run coverage
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/web"
    COMMENT "Lint, typecheck dan test frontend"
    USES_TERMINAL VERBATIM)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(TravelCutOptions)
include(EmbedFiles)

find_package(CLI11 CONFIG REQUIRED)
find_package(cpr CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(nlohmann_json_schema_validator CONFIG REQUIRED)
find_package(OpenCV CONFIG REQUIRED COMPONENTS core imgproc imgcodecs dnn)
find_package(OpenSSL REQUIRED)
find_package(unofficial-nayuki-qr-code-generator CONFIG REQUIRED)
find_package(Drogon CONFIG REQUIRED)
find_package(reproc++ CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(tl-expected CONFIG REQUIRED)
find_package(whisper CONFIG REQUIRED)
find_package(yaml-cpp CONFIG REQUIRED)

add_subdirectory(src)

if(TRAVELCUT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
