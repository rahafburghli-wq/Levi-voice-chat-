cmake_minimum_required(VERSION 3.22)
project(levi_voice_chat LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT ANDROID OR NOT ANDROID_ABI STREQUAL "arm64-v8a")
  message(FATAL_ERROR "Levi Voice Chat is Android ARM64 only (arm64-v8a).")
endif()

get_filename_component(VOICE_CHAT_ROOT "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
set(PRELOADER_ANDROID_ROOT "${VOICE_CHAT_ROOT}/third_party/preloader" CACHE PATH
    "Path to LiteLDev/preloader-android")
if(NOT EXISTS "${PRELOADER_ANDROID_ROOT}/include/pl/Config.hpp")
  message(FATAL_ERROR "Missing preloader-android at ${PRELOADER_ANDROID_ROOT}")
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

FetchContent_Declare(nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.11.3)
FetchContent_Declare(boost_pfr
  GIT_REPOSITORY https://github.com/boostorg/pfr.git
  GIT_TAG boost-1.88.0)
FetchContent_Declare(magic_enum
  GIT_REPOSITORY https://github.com/Neargye/magic_enum.git
  GIT_TAG v0.9.7)
FetchContent_Declare(fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt.git
  GIT_TAG 11.2.0)

set(FMT_DOC OFF CACHE BOOL "" FORCE)
set(FMT_TEST OFF CACHE BOOL "" FORCE)
set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)

set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(opus
  GIT_REPOSITORY https://github.com/xiph/opus.git
  GIT_TAG v1.5.2)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_Declare(mbedtls
  GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
  GIT_TAG v3.6.4)

FetchContent_MakeAvailable(nlohmann_json boost_pfr magic_enum fmt opus mbedtls)

add_subdirectory("${PRELOADER_ANDROID_ROOT}" "${CMAKE_BINARY_DIR}/_preloader_android")

add_library(levi_voice_chat SHARED src/VoiceChat.cpp)
set_target_properties(levi_voice_chat PROPERTIES
  OUTPUT_NAME "levi_voice_chat"
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN YES)

target_include_directories(levi_voice_chat PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/src"
  "${PRELOADER_ANDROID_ROOT}/include")

find_library(ANDROID_LOG_LIB log REQUIRED)
find_library(ANDROID_LIB android REQUIRED)
find_library(AAUDIO_LIB aaudio REQUIRED)

target_link_libraries(levi_voice_chat PRIVATE
  preloader nlohmann_json::nlohmann_json Boost::pfr magic_enum::magic_enum
  fmt::fmt opus mbedtls mbedx509 mbedcrypto
  "${AAUDIO_LIB}" "${ANDROID_LOG_LIB}" "${ANDROID_LIB}")

target_compile_options(levi_voice_chat PRIVATE
  -Wall -Wextra -Wpedantic
  -fvisibility=hidden -fvisibility-inlines-hidden)

set(VOICE_PACKAGE_ID "levi_voice_chat")
set(VOICE_PACKAGE_VERSION "0.3.2-beta.1")
set(PACKAGE_ROOT "${CMAKE_BINARY_DIR}/package")
set(LEVIPACK_STAGE "${PACKAGE_ROOT}/levipack/${VOICE_PACKAGE_ID}")
set(MCMOD_STAGE "${PACKAGE_ROOT}/mcmod")
# add_custom_command() enters its working directory before executing any commands.
# Create both archive working directories at configure time.
file(MAKE_DIRECTORY "${PACKAGE_ROOT}/levipack" "${MCMOD_STAGE}")
set(VOICE_LEVIPACK "${CMAKE_BINARY_DIR}/LeviVoiceChat.levipack")
set(VOICE_MCMOD "${CMAKE_BINARY_DIR}/LeviVoiceChat.mcmod")

add_custom_command(
  OUTPUT "${VOICE_LEVIPACK}"
  COMMAND "${CMAKE_COMMAND}" -E rm -rf "${LEVIPACK_STAGE}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${LEVIPACK_STAGE}/config"
  COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_LIST_DIR}/manifest.json" "${LEVIPACK_STAGE}/manifest.json"
  COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_LIST_DIR}/config/config.json" "${LEVIPACK_STAGE}/config/config.json"
  COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_LIST_DIR}/config/config.schema.json" "${LEVIPACK_STAGE}/config/config.schema.json"
  COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:levi_voice_chat>" "${LEVIPACK_STAGE}/liblevi_voice_chat.so"
  COMMAND "${CMAKE_COMMAND}" -E tar cfv "${VOICE_LEVIPACK}" --format=zip "${VOICE_PACKAGE_ID}"
  WORKING_DIRECTORY "${PACKAGE_ROOT}/levipack"
  DEPENDS levi_voice_chat "${CMAKE_CURRENT_LIST_DIR}/manifest.json"
          "${CMAKE_CURRENT_LIST_DIR}/config/config.json"
          "${CMAKE_CURRENT_LIST_DIR}/config/config.schema.json"
  COMMENT "Packaging Android ARM64 Levi Voice Chat LeviPack"
  VERBATIM)

add_custom_command(
  OUTPUT "${VOICE_MCMOD}"
  # Keep MCMOD_STAGE itself: CMake uses it as the command's working directory.
  COMMAND "${CMAKE_COMMAND}" -E rm -f "${MCMOD_STAGE}/manifest.json" "${MCMOD_STAGE}/liblevi_voice_chat.so"
  COMMAND "${CMAKE_COMMAND}" -E rm -rf "${MCMOD_STAGE}/config"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${MCMOD_STAGE}/config"
  COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_LIST_DIR}/manifest.json" "${MCMOD_STAGE}/manifest.json"
  COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_LIST_DIR}/config/config.json" "${MCMOD_STAGE}/config/config.json"
  COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_LIST_DIR}/config/config.schema.json" "${MCMOD_STAGE}/config/config.schema.json"
  COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:levi_voice_chat>" "${MCMOD_STAGE}/liblevi_voice_chat.so"
  COMMAND "${CMAKE_COMMAND}" -E tar cfv "${VOICE_MCMOD}" --format=zip
          manifest.json liblevi_voice_chat.so config
  WORKING_DIRECTORY "${MCMOD_STAGE}"
  DEPENDS levi_voice_chat "${CMAKE_CURRENT_LIST_DIR}/manifest.json"
          "${CMAKE_CURRENT_LIST_DIR}/config/config.json"
          "${CMAKE_CURRENT_LIST_DIR}/config/config.schema.json"
  COMMENT "Packaging root-layout LeviMC .mcmod"
  VERBATIM)

add_custom_target(levi_package DEPENDS "${VOICE_LEVIPACK}" "${VOICE_MCMOD}")
