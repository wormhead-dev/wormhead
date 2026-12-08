# SPDX-License-Identifier: GPL-3.0-or-later
# Compile through ccache when it is installed (docs/building.md).
#
# WH_CCACHE=AUTO (the default) uses ccache when find_program finds it, ON
# fails the configure without it, OFF never uses it. Only the Ninja and
# Makefile generators run compiler launchers: under the Visual Studio
# generator (the `vs` preset) this does nothing, so a cached MSVC build uses a
# Ninja preset or `-G "Ninja Multi-Config"` from a developer prompt.
#
# MSVC and clang-cl: ccache cannot cache /Zi or /ZI, which write one .pdb per
# target from every compile, so the debug information goes into the objects
# (/Z7, CMake's "Embedded") instead. The linker still writes the .pdb.
#
# Included from this project's CMakeLists.txt and from a project that adds it
# with add_subdirectory(); the first include wins.
include_guard(GLOBAL)

set(WH_CCACHE AUTO CACHE STRING "Compile through ccache: AUTO (when found), ON (required) or OFF")
set_property(CACHE WH_CCACHE PROPERTY STRINGS AUTO ON OFF)

if(WH_CCACHE STREQUAL "OFF")
    return()
endif()
if(CMAKE_GENERATOR MATCHES "Visual Studio")
    if(WH_CCACHE STREQUAL "ON")
        message(WARNING "WH_CCACHE=ON: the ${CMAKE_GENERATOR} generator ignores compiler launchers; use Ninja")
    endif()
    return()
endif()

find_program(WH_CCACHE_PROGRAM ccache)
if(NOT WH_CCACHE_PROGRAM)
    if(WH_CCACHE STREQUAL "ON")
        message(FATAL_ERROR "WH_CCACHE=ON but ccache was not found")
    endif()
    return()
endif()

# A launcher given on the command line or in the environment
# (CMAKE_<LANG>_COMPILER_LAUNCHER) is kept.
foreach(language C CXX)
    if(NOT CMAKE_${language}_COMPILER_LAUNCHER)
        set(CMAKE_${language}_COMPILER_LAUNCHER ${WH_CCACHE_PROGRAM})
    endif()
endforeach()

if(MSVC AND NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()
# ccache cannot cache a compile that uses a precompiled header (SDL3 adds one
# to all of its sources).
if(NOT DEFINED CMAKE_DISABLE_PRECOMPILE_HEADERS)
    set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
endif()
# Nothing in the project is a C++20 module, and the dependency scan runs the
# preprocessor once more per file, outside the cache, on every build.
if(NOT DEFINED CMAKE_CXX_SCAN_FOR_MODULES)
    set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
endif()

message(STATUS "Compiling through ${CMAKE_CXX_COMPILER_LAUNCHER}")
