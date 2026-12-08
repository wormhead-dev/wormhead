# SPDX-License-Identifier: GPL-3.0-or-later
include_guard(GLOBAL)

CPMAddPackage(
    NAME SDL3
    GITHUB_REPOSITORY libsdl-org/SDL
    VERSION 3.4.18
    GIT_TAG release-3.4.18
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "SDL_SHARED OFF"
            "SDL_STATIC ON"
            "SDL_TEST_LIBRARY OFF"
            "SDL_TESTS OFF"
            "SDL_EXAMPLES OFF"
            "SDL_INSTALL OFF")
set_target_properties(SDL3-static PROPERTIES FOLDER external)
