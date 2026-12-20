# SPDX-License-Identifier: GPL-3.0-or-later
# GitHub's latest-release answer is JSON; simdjson parses it strictly and
# quickly, and the fuzz target exercises the same parser.
include_guard(GLOBAL)

CPMAddPackage(
    NAME simdjson
    GITHUB_REPOSITORY simdjson/simdjson
    VERSION 5.4.1
    GIT_TAG v5.4.1
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "BUILD_SHARED_LIBS OFF"
            "SIMDJSON_DEVELOPER_MODE OFF"
            "SIMDJSON_INSTALL OFF")
set_target_properties(simdjson PROPERTIES FOLDER external)
