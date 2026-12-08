# SPDX-License-Identifier: GPL-3.0-or-later
# The app's log. It formats with std::format, so it brings no fmt of its own,
# and on Windows it opens files by wide names, so a user folder with letters
# outside the local code page still takes the log.
include_guard(GLOBAL)

CPMAddPackage(
    NAME spdlog
    GITHUB_REPOSITORY gabime/spdlog
    VERSION 1.17.0
    GIT_TAG v1.17.0
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "SPDLOG_USE_STD_FORMAT ON"
            "SPDLOG_BUILD_SHARED OFF"
            "SPDLOG_BUILD_EXAMPLE OFF"
            "SPDLOG_BUILD_TESTS OFF"
            "SPDLOG_INSTALL OFF"
            "SPDLOG_WCHAR_FILENAMES ON")
# std::format makes it ask for C++20; it builds in the project's standard.
set_target_properties(spdlog PROPERTIES CXX_STANDARD 23 FOLDER external)
