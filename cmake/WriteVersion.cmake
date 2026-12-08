# SPDX-License-Identifier: GPL-3.0-or-later
# Writes OUTPUT from TEMPLATE (code/app/core/src/build_version.cc.in) with
# VERSION and the commit checked out in SOURCE_DIR, read with GIT. Run with
# cmake -P on every build (cmake/Version.cmake). configure_file leaves OUTPUT
# alone when nothing in it changed, so nothing is compiled again.
# Script mode sets no policies, so the script asks for the project's own.
cmake_minimum_required(VERSION 3.28)

set(commit "")
if(GIT)
    execute_process(COMMAND ${GIT} rev-parse --short=12 HEAD
                    WORKING_DIRECTORY ${SOURCE_DIR}
                    RESULT_VARIABLE failed
                    OUTPUT_VARIABLE head
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET)
    if(NOT failed)
        set(commit ${head})
        # Files not committed yet; untracked ones don't count. The status takes
        # no index lock, so a build in the background never blocks a commit.
        execute_process(COMMAND ${GIT} --no-optional-locks status --porcelain --untracked-files=no
                        WORKING_DIRECTORY ${SOURCE_DIR}
                        OUTPUT_VARIABLE changes
                        ERROR_QUIET)
        if(NOT changes STREQUAL "")
            string(APPEND commit "-modified")
        endif()
    endif()
endif()

configure_file(${TEMPLATE} ${OUTPUT} @ONLY)
