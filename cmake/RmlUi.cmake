# SPDX-License-Identifier: GPL-3.0-or-later
# RmlUi, the library the front end draws its interface with: documents in RML
# and style sheets in RCSS, laid out by RmlUi and drawn through the render
# interface the front end gives it. FreeType reads its fonts. Both are fetched
# with CPM.cmake and built as static libraries with the project's compiler,
# standard library, runtime and sanitizer settings, their headers system
# headers to the project's code. Gives RmlUi::Core, RmlUi::Debugger and
# RmlUi::RmlUi (both).
#
# Included by this project's CMakeLists.txt (WH_RMLUI), and by a project that
# adds the libraries with add_subdirectory() and draws with RmlUi; the first
# include wins.
include_guard(GLOBAL)

# FreeType 2.15.0, with its own zlib for compressed fonts and none of the
# system's libraries (bzip2, libpng, HarfBuzz, Brotli, macOS's HVF), so every
# platform reads a font the same way.
CPMAddPackage(
    NAME freetype
    GITHUB_REPOSITORY freetype/freetype
    VERSION 2.15.0
    GIT_TAG VER-2-15-0
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "BUILD_SHARED_LIBS OFF"
            "FT_DISABLE_ZLIB ON"
            "FT_DISABLE_BZIP2 ON"
            "FT_DISABLE_PNG ON"
            "FT_DISABLE_HARFBUZZ ON"
            "FT_DISABLE_BROTLI ON"
            "FT_DISABLE_HVF ON")
# The name RmlUi links FreeType by.
add_library(Freetype::Freetype ALIAS freetype)

# RmlUi 6.3, with FreeType as its font engine and none of its optional
# parts: no samples, Lua bindings, Lottie or SVG plugins, or Tracy. It takes
# the FreeType above, never one installed on the system. Its SDL_GPU renderer
# gets multisampling from patches/rmlui-sdl-gpu-msaa.patch, applied by Git: a
# Git that checks files out with CR LF (core.autocrlf) gives RmlUi's sources
# CR LF ends, which --ignore-whitespace lets the patch's LF lines match, and a
# patch.exe found first on the PATH (Strawberry Perl's 2.5.9) fails on them.
#
# CPM's source cache keeps the patched sources under the patch's hash, so a
# changed patch is applied to a fresh copy. Without the cache the sources are
# in the build folder:
# - UPDATE_DISCONNECTED keeps the checkout as it is between configures, so
#   the patch step doesn't run again on sources it patched already.
# - The patch step's command names the patch's hash, so a changed patch runs
#   the step again. It fails on sources that hold the older patch, and says
#   how to put them back first.
# - A new RmlUi version wants a fresh build folder: the checkout isn't
#   updated from the remote, so the new tag isn't there.
find_package(Git REQUIRED)
set(WH_RMLUI_PATCH "${CMAKE_CURRENT_LIST_DIR}/patches/rmlui-sdl-gpu-msaa.patch")
file(SHA256 "${WH_RMLUI_PATCH}" WH_RMLUI_PATCH_HASH)
string(SUBSTRING "${WH_RMLUI_PATCH_HASH}" 0 12 WH_RMLUI_PATCH_HASH)
set(WH_RMLUI_PATCH_NOTE
    "Applying ${WH_RMLUI_PATCH} (${WH_RMLUI_PATCH_HASH}). If it does not apply, RmlUi's sources hold an older patch: run `git checkout .` in ${FETCHCONTENT_BASE_DIR}/rmlui-src and configure again.")
CPMAddPackage(
    NAME RmlUi
    GITHUB_REPOSITORY mikke89/RmlUi
    VERSION 6.3
    GIT_TAG 6.3
    UPDATE_DISCONNECTED YES
    PATCH_COMMAND "${CMAKE_COMMAND}" -E echo "${WH_RMLUI_PATCH_NOTE}"
          COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${WH_RMLUI_PATCH}"
    CUSTOM_CACHE_KEY "6.3-${WH_RMLUI_PATCH_HASH}"
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "BUILD_SHARED_LIBS OFF"
            "RMLUI_FONT_ENGINE freetype"
            "RMLUI_SAMPLES OFF"
            "RMLUI_LUA_BINDINGS OFF"
            "RMLUI_LOTTIE_PLUGIN OFF"
            "RMLUI_SVG_PLUGIN OFF"
            "RMLUI_TRACY_PROFILING OFF"
            "CMAKE_DISABLE_FIND_PACKAGE_Freetype ON")
set_target_properties(freetype rmlui_core rmlui_debugger PROPERTIES FOLDER external)
