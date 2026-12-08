# SPDX-License-Identifier: GPL-3.0-or-later
# The app's command line. Header-only; its errors are exceptions, which
# CommandLine::parse catches and returns as a value.
include_guard(GLOBAL)

CPMAddPackage(
    NAME cxxopts
    GITHUB_REPOSITORY jarro2783/cxxopts
    VERSION 3.3.1
    GIT_TAG v3.3.1
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "CXXOPTS_BUILD_EXAMPLES OFF"
            "CXXOPTS_BUILD_TESTS OFF"
            "CXXOPTS_ENABLE_INSTALL OFF")
