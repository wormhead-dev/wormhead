# SPDX-License-Identifier: GPL-3.0-or-later
# SDL3_image, with the formats the app reads and no saving: PNG for the
# interface's pictures (rmlui_sdl_gpu, cmake/RmlUiSdlGpu.cmake), and BMP,
# JPG, PCX and TGA for the pictures the Map editor imports (wh-app-sdl). PNG
# and JPG are read by the stb_image inside SDL3_image, so it needs no other
# library. Included after cmake/SDL.cmake.
include_guard(GLOBAL)

CPMAddPackage(
    NAME SDL3_image
    GITHUB_REPOSITORY libsdl-org/SDL_image
    VERSION 3.4.8
    GIT_TAG release-3.4.8
    # Only the cmake folder, which holds no submodule: none of the libraries
    # SDL3_image vendors (SDLIMAGE_VENDORED is off) is cloned, over 1 GB.
    GIT_SUBMODULES "cmake"
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "BUILD_SHARED_LIBS OFF"
            "SDLIMAGE_VENDORED OFF"
            "SDLIMAGE_DEPS_SHARED OFF"
            "SDLIMAGE_INSTALL OFF"
            "SDLIMAGE_SAMPLES OFF"
            "SDLIMAGE_TESTS OFF"
            "SDLIMAGE_BACKEND_STB ON"
            "SDLIMAGE_BACKEND_WIC OFF"
            "SDLIMAGE_BACKEND_IMAGEIO OFF"
            "SDLIMAGE_PNG ON"
            "SDLIMAGE_PNG_LIBPNG OFF"
            "SDLIMAGE_PNG_SAVE OFF"
            "SDLIMAGE_ANI OFF"
            "SDLIMAGE_AVIF OFF"
            "SDLIMAGE_BMP ON"
            "SDLIMAGE_BMP_SAVE OFF"
            "SDLIMAGE_GIF OFF"
            "SDLIMAGE_JPG ON"
            "SDLIMAGE_JPG_SAVE OFF"
            "SDLIMAGE_JXL OFF"
            "SDLIMAGE_LBM OFF"
            "SDLIMAGE_PCX ON"
            "SDLIMAGE_PNM OFF"
            "SDLIMAGE_QOI OFF"
            "SDLIMAGE_SVG OFF"
            "SDLIMAGE_TGA ON"
            "SDLIMAGE_TGA_SAVE OFF"
            "SDLIMAGE_TIF OFF"
            "SDLIMAGE_WEBP OFF"
            "SDLIMAGE_XCF OFF"
            "SDLIMAGE_XPM OFF"
            "SDLIMAGE_XV OFF")
set_target_properties(SDL3_image-static PROPERTIES FOLDER external)
