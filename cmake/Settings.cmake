# SPDX-License-Identifier: GPL-3.0-or-later
# The build settings every library and its tests share: the warnings, ccache,
# the IDE's folders, MSVC's optimizer and charset, the coverage, sanitizer and
# fuzz builds, the time limit of the app tests that have one, Catch2 and the
# tests' datasets.
# Included once by this project's CMakeLists.txt, or by a project that adds
# the libraries with add_subdirectory() and wants the same settings.
include_guard(GLOBAL)

include(${CMAKE_CURRENT_LIST_DIR}/Ccache.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/Warnings.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/Ide.cmake)

# MSVC's SSA optimizer (19.51 at /O2) folds a wrapped 32-bit difference that
# is multiplied and then divided, wrapping_mul(wrapping_sub(a, b), 100) / 50,
# into (a - b) * 2 and loses the wrap WA.exe keeps (docs/style-guide.md), so
# it is off for every MSVC build.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_compile_options(/d2SSAOptimizer-)
endif()

# Without /utf-8 MSVC reads a source file in the system's code page and
# writes its narrow literals in it too, where GCC and Clang take UTF-8 for
# both: "\u00e9" would be one byte on a Western Windows and two elsewhere.
# With it every target reads and writes UTF-8 alike, as spdlog's users did.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_compile_options(/utf-8)
endif()

option(WH_COVERAGE "Instrument for llvm-cov source-based coverage (Clang or clang-cl)" OFF)
option(WH_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (Clang or clang-cl)" OFF)
option(WH_FUZZ "Build the libFuzzer targets instead of the unit tests (Clang or clang-cl)" OFF)
# How long a test may run, in seconds, in the app's test programs that wait on
# a window, a GPU, a socket or another machine's turn: core, game, gpu,
# network, rmlui, sdl, update and wormnet. The limit keeps a wait that never
# ends from blocking the suite. The app's other test programs have no limit.
# Under the sanitizers a match steps many times slower: a test that plays four
# online matches to their end takes about ten minutes there, and longer on a
# shared runner.
set(WH_APP_TEST_TIMEOUT 60)
if(WH_SANITIZE)
    set(WH_APP_TEST_TIMEOUT 1800)
endif()
# What the tests read that this repository does not hold: the installed game,
# the matches recorded inside WA.exe and the players' replays. A test that
# needs one skips when its folder is not set (tests/support, wh-test-support), or
# fails when WH_DATASETS_REQUIRED is on.
# Each takes its first value from the environment variable of its name.
set(WA_GAME_DIR "$ENV{WA_GAME_DIR}" CACHE PATH "Worms Armageddon 3.8.1's folder, for the tests that read the installed game")
set(WH_RECORDINGS_DIR "$ENV{WH_RECORDINGS_DIR}" CACHE PATH
    "The matches recorded inside WA.exe (.wasim), for the tests that play them")
set(WH_REPLAYS_DIR "$ENV{WH_REPLAYS_DIR}" CACHE PATH "The players' replays (.WAgame), for the tests that read them")
set(WH_DATASETS_REQUIRED "$ENV{WH_DATASETS_REQUIRED}" CACHE BOOL
    "Fail, not skip, a test whose recordings or replays are missing")

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    set(WH_CLANG_CL ON)
endif()
if(WH_COVERAGE OR WH_SANITIZE OR WH_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "WH_COVERAGE, WH_SANITIZE and WH_FUZZ need Clang or clang-cl (see CMakePresets.json)")
    endif()
endif()
if((WH_COVERAGE OR WH_SANITIZE OR WH_FUZZ) AND WH_CLANG_CL)
    # CMake links with lld-link directly, not through clang-cl, so the
    # runtimes the clang-cl driver would add are found and named here.
    get_filename_component(wh_llvm_bin ${CMAKE_CXX_COMPILER} DIRECTORY)
    file(GLOB wh_clang_runtime_dirs ${wh_llvm_bin}/../lib/clang/*/lib/windows)
    link_directories(${wh_clang_runtime_dirs})
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(WH_CLANG_RUNTIME_ARCH x86_64)
    else()
        set(WH_CLANG_RUNTIME_ARCH i386)
    endif()
endif()

if(WH_COVERAGE)
    # With clang-cl the objects pull in the profile runtime themselves; the
    # Clang driver links it when told.
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping)
    if(NOT WH_CLANG_CL)
        add_link_options(-fprofile-instr-generate)
    endif()
endif()
if((WH_SANITIZE OR WH_FUZZ) AND WH_CLANG_CL)
    # The runtimes `clang-cl -fsanitize=address -###` links with the static CRT.
    if(NOT CMAKE_MSVC_RUNTIME_LIBRARY STREQUAL "MultiThreaded")
        message(FATAL_ERROR "WH_SANITIZE and WH_FUZZ need CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded (the presets set it)")
    endif()
    add_link_options(/WHOLEARCHIVE:clang_rt.asan_static_runtime_thunk-${WH_CLANG_RUNTIME_ARCH}.lib
                     clang_rt.asan_dynamic-${WH_CLANG_RUNTIME_ARCH}.lib)
endif()
if(WH_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all)
    if(NOT WH_CLANG_CL)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()
# WH_FUZZER_LINK_OPTIONS links a fuzz target with libFuzzer's main.
if(WH_FUZZ AND WH_CLANG_CL)
    # The libFuzzer runtime is built without the MSVC STL's ASan container
    # annotations, so they are switched off to link with it.
    add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=all
                        -D_DISABLE_STRING_ANNOTATION -D_DISABLE_VECTOR_ANNOTATION)
    # clang-cl 23's coverage instrumentation of a function that catches C++
    # exceptions breaks the unwinding on Windows x64: a caught throw ends the
    # process (exit code 3). A file that throws and catches is listed here
    # and loses comparison and indirect-call feedback, not its counters.
    set(WH_FUZZ_EXCEPTION_OPTIONS -fno-sanitize-coverage=trace-cmp,indirect-calls)
    set(WH_FUZZER_LINK_OPTIONS /WHOLEARCHIVE:clang_rt.fuzzer-${WH_CLANG_RUNTIME_ARCH}.lib)
elseif(WH_FUZZ)
    add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
    set(WH_FUZZER_LINK_OPTIONS -fsanitize=fuzzer)
endif()

if(NOT WH_FUZZ)
    # Catch2 is built in the tests' standard: it decides from its own build
    # whether it prints std::string_view, and MSVC's default (C++14) leaves
    # the printer the tests ask for undefined.
    set(CMAKE_CXX_STANDARD 23)
    CPMAddPackage(NAME Catch2 GITHUB_REPOSITORY catchorg/Catch2 VERSION 3.7.1)
    list(APPEND CMAKE_MODULE_PATH ${Catch2_SOURCE_DIR}/extras)
    # Its headers are system headers to the tests, so the warnings stop at
    # the project's own code.
    set_target_properties(Catch2 Catch2WithMain PROPERTIES SYSTEM TRUE FOLDER external)
endif()
