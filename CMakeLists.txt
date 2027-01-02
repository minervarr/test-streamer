# test_Streamer: builds the whole program (CLI `streamer`, library streamer_core, and, when a Slang compiler
# is available or -DSTREAMER_GUI=ON, the Vulkan GUI `streamer_gui` and the Debug-only `streamer_gui_capture`)
# and registers its only automated test, `streamer_gui_selftest` (`streamer_gui --selftest`, headless: no
# window, no GPU, no network).
#
# The program lives in a SIBLING repository (src_Streamer); the documentation in another (doc_Streamer).
# Nothing is nested; override the paths with the cache variables:
#
#   cmake -S test_Streamer -B build -G Ninja && cmake --build build && ctest --test-dir build
#
# src_Streamer needs its submodules checked out (git submodule update --init --recursive; this includes
# src_VulkanCanvas and src_VulkanFontEngine), and the sibling repos test_VulkanCanvas (Wayland glue) and test_VulkanFontEngine.
# CMake downloads CLI11, tomlplusplus and the SQLite amalgamation at configure time (network). The Android
# app is NOT built or tested from here.
cmake_minimum_required(VERSION 3.22)
project(streamer_tests LANGUAGES C CXX)

set(STREAMER_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src_Streamer" CACHE PATH
    "Path of the Streamer repository (src_Streamer)")
set(STREAMER_DOC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../doc_Streamer" CACHE PATH
    "Path of the Streamer documentation repository (doc_Streamer)")

get_filename_component(STREAMER_SRC_DIR "${STREAMER_SRC_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
get_filename_component(STREAMER_DOC_DIR "${STREAMER_DOC_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
if(NOT EXISTS "${STREAMER_SRC_DIR}/CMakeLists.txt" OR NOT EXISTS "${STREAMER_SRC_DIR}/src/download.cpp")
  message(FATAL_ERROR
    "test_Streamer: the program (src_Streamer) was not found at '${STREAMER_SRC_DIR}'.\n"
    "Clone/place src_Streamer next to test_Streamer, or pass -DSTREAMER_SRC_DIR=/path/to/src_Streamer.")
endif()
if(NOT EXISTS "${STREAMER_DOC_DIR}/README.md")
  message(STATUS "test_Streamer: doc_Streamer not found at '${STREAMER_DOC_DIR}' (no test needs it).")
endif()

# The monolith's top-level project() set CMAKE_BUILD_TYPE to Release by default; the original test run used
# Debug (which also builds streamer_gui_capture). Debug is the default of this repository.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

enable_testing()

# Linux Wayland window glue (not part of src_): the working copy kept in test_VulkanCanvas
# (recipe: doc_VulkanCanvas/recipes/RECIPE_LINUX_WAYLAND.tex). Must be set before src_Streamer is added.
# app_shell's min-text-size generator lives in test_VulkanFontEngine (needs its FreeType submodule).
set(FONT_ENGINE_TEST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../test_VulkanFontEngine" CACHE PATH
    "test_VulkanFontEngine checkout (tools/min_text_size)")

# The program. Without a graphical interface: the backend and the presenters (src_Streamer, target streamer_core).
# With one (the desktop interface of this machine, sibling src_linux_Streamer, and a Slang compiler): through that
# platform repository, which adds src_Streamer itself, and that is where streamer_gui and its tests come from.
# STREAMER_SRC_DIR is handed down so the SIBLING src_Streamer (the one being edited) is built, not the submodule copy.
set(STREAMER_LINUX_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src_linux_Streamer" CACHE PATH
    "Desktop interface repository (src_linux_Streamer)")
set(_gui_default OFF)
if(UNIX AND NOT ANDROID AND EXISTS "${STREAMER_LINUX_DIR}/CMakeLists.txt")
  find_program(_slangc_probe slangc HINTS /opt/shader-slang/bin)
  if(_slangc_probe OR VCE_SLANGC OR DEFINED ENV{VULKAN_SDK})
    set(_gui_default ON)
  endif()
endif()
option(STREAMER_GUI "Build the desktop interface (src_linux_Streamer) and its tests" ${_gui_default})
if(STREAMER_GUI)
  get_filename_component(STREAMER_LINUX_DIR "${STREAMER_LINUX_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
  add_subdirectory("${STREAMER_LINUX_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/linux")
else()
  add_subdirectory("${STREAMER_SRC_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/program")
endif()

# ── Developer CLI `streamer` (cli/main.cpp) ─────────────────────────────────
# It used to be src/main.cpp. A command-line front end is a developer tool, so it lives here; the essential
# repository only provides streamer_core (backend shared by the GUI and this CLI). Output: <build>/streamer, as before.
include(FetchContent)
FetchContent_Declare(CLI11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
    GIT_TAG        v2.4.2
)
FetchContent_MakeAvailable(CLI11)
add_executable(streamer cli/main.cpp)
# Same standard as src_Streamer (its CMAKE_CXX_STANDARD is directory-scoped): the CLI uses std::filesystem::path::u8string()
# as std::string, which only compiles as C++17.
set_target_properties(streamer PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(streamer PRIVATE streamer_core CLI11::CLI11)
if(MSVC)
    target_compile_options(streamer PRIVATE /MP /W3 /utf-8
        $<$<CONFIG:Release>:/O2> $<$<CONFIG:Release>:/Ob2>
        $<$<CONFIG:Release>:/arch:AVX2>)
endif()

# ── streamer_gui_capture: headless, native-resolution UI screenshot tool (tools/capture) ──
# Debug-only, Linux-only. Needs the GUI to be configured (it reuses its shader and font targets).
if(TARGET streamer_gui AND CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT WIN32 AND NOT ANDROID)
    if(NOT STREAMER_ANDROID_DIR)
    set(STREAMER_ANDROID_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src_android_Streamer")
  endif()
  add_subdirectory(tools/capture)
endif()

# Same name and command as the monolith's gui/CMakeLists.txt (desktop only, when the GUI is built).
if(TARGET streamer_gui AND NOT ANDROID)
  add_test(NAME streamer_gui_selftest COMMAND streamer_gui --selftest)
endif()

# The search box language and the durations it understands: pure logic, always built.
add_executable(query_dsl_test tests/query_dsl_test.cc)
target_link_libraries(query_dsl_test PRIVATE streamer_core)
add_test(NAME query_dsl_test COMMAND query_dsl_test)

# The presenters run headless: the same state and actions serve the phone and the desktop interface.
add_executable(presenters_test tests/presenters_test.cc)
target_link_libraries(presenters_test PRIVATE streamer_core)
add_test(NAME presenters_test COMMAND presenters_test)

# Library layout/manifests: versioned assets, sanitizing, new-layout scan/delete.
add_executable(library_store_test tests/library_store_test.cc)
set_target_properties(library_store_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(library_store_test PRIVATE streamer_core)
add_test(NAME library_store_test COMMAND library_store_test)

# The parity rule: both interfaces must use every presenter action (ui_actions.hh), or ESSENCE.tex declares why not.
add_executable(parity_test tests/parity_test.cc)
target_link_libraries(parity_test PRIVATE streamer_core)
get_filename_component(_ws "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
add_test(NAME parity_test COMMAND parity_test "${STREAMER_SRC_DIR}"
         "${_ws}/src_linux_Streamer/gui/src" "${_ws}/src_android_Streamer/gui/src")
