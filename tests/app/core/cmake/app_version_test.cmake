# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the app (APP) with --version and checks that it prints
# "wormhead VERSION", maybe with its commit, and exits at once with 0. Run
# with cmake -P by ctest (tests/app/core/CMakeLists.txt).
cmake_minimum_required(VERSION 3.28)

execute_process(COMMAND ${APP} --version
                RESULT_VARIABLE result
                OUTPUT_VARIABLE printed
                ERROR_VARIABLE errors
                TIMEOUT 20)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "wormhead --version returned \"${result}\": ${errors}")
endif()
string(REPLACE "." "\\." version_pattern ${VERSION})
if(NOT printed MATCHES "^wormhead ${version_pattern}( \\([0-9a-f]+(-modified)?\\))?\r?\n$")
    message(FATAL_ERROR "wormhead --version printed \"${printed}\"")
endif()
