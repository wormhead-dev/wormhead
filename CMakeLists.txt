# SPDX-License-Identifier: GPL-3.0-or-later
# WORMHEAD's libraries (docs/architecture.md). The project builds on its own (cmake
# --preset <name>, see CMakePresets.json); a project that uses the libraries
# includes cmake/Settings.cmake and adds each code/engine/<name> it needs. The tests
# are in tests/ and the fuzz targets in fuzz/, a folder per library.
cmake_minimum_required(VERSION 3.28)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(wormhead LANGUAGES C CXX)
    include(cmake/CPM.cmake)
    enable_testing()
endif()
include(cmake/Settings.cmake)

# Each target in its folder in the IDE (cmake/Ide.cmake).
set(CMAKE_FOLDER engine)
add_subdirectory(code/engine/math)
add_subdirectory(code/engine/ids)
add_subdirectory(code/engine/filesystem)
add_subdirectory(code/engine/sim)
add_subdirectory(code/engine/assets)
add_subdirectory(code/engine/renderer/base)
add_subdirectory(code/engine/renderer/backend-cpu)
add_subdirectory(code/engine/renderer/backend-gpu)
add_subdirectory(code/engine/renderer/match-view)
add_subdirectory(code/engine/audio)
add_subdirectory(code/engine/protocol)
add_subdirectory(code/engine/match-setup)
add_subdirectory(code/engine/controls)
add_subdirectory(code/engine/match-engine)
add_subdirectory(code/engine/highlights)
# RmlUi and FreeType, which the front end draws its interface with
# (cmake/RmlUi.cmake), and their tests in tests/deps/rmlui. No fuzz target uses
# them.
option(WH_RMLUI "Fetch and build RmlUi and FreeType (cmake/RmlUi.cmake) and their tests" ON)
if(WH_RMLUI AND NOT WH_FUZZ)
    include(cmake/RmlUi.cmake)
endif()
# No fuzz target uses the app. Its interface draws with RmlUi, so the app
# fetches it whether or not WH_RMLUI is on.
option(WH_APP "Fetch and build SDL3, SDL3_image, spdlog, toml++, cxxopts and curl (cmake/SDL.cmake, cmake/SDL_image.cmake, cmake/spdlog.cmake, cmake/tomlplusplus.cmake, cmake/cxxopts.cmake, cmake/curl.cmake), the app's libraries, the app and their tests" ON)
if(WH_APP AND NOT WH_FUZZ)
    include(cmake/RmlUi.cmake)
    include(cmake/SDL.cmake)
    include(cmake/SDL_image.cmake)
    include(cmake/RmlUiSdlGpu.cmake)
    include(cmake/spdlog.cmake)
    include(cmake/tomlplusplus.cmake)
    include(cmake/cxxopts.cmake)
    include(cmake/curl.cmake)
    include(cmake/Version.cmake)
    set(CMAKE_FOLDER app)
    add_subdirectory(code/app/utils)
    if(WIN32)
        add_subdirectory(code/app/windows)
    endif()
    add_subdirectory(code/app/network)
    add_subdirectory(code/app/wormnet)
    add_subdirectory(code/app/sdl)
    add_subdirectory(code/app/steam)
    add_subdirectory(code/app/ui)
    add_subdirectory(code/app/menu)
    add_subdirectory(code/app/sound)
    add_subdirectory(code/app/rmlui)
    add_subdirectory(code/app/game)
    add_subdirectory(code/app/gpu)
    add_subdirectory(code/app/core)
endif()
# The fuzz targets and their seeds (fuzz/<library>), which the sim's seed
# writer test writes.
set(WH_FUZZ_DIR ${CMAKE_CURRENT_SOURCE_DIR}/fuzz)
if(WH_FUZZ)
    set(CMAKE_FOLDER fuzz)
    add_subdirectory(fuzz)
else()
    set(CMAKE_FOLDER tests)
    add_subdirectory(tests)
    # The command-line checks over the libraries.
    set(CMAKE_FOLDER tools)
    add_subdirectory(code/tools)
endif()
