# SPDX-License-Identifier: GPL-3.0-or-later
# RmlUi's own SDL_GPU renderer (Backends/RmlUi_Renderer_SDL_GPU.cpp), which
# draws the interface, built from RmlUi's sources, with the multisampling
# cmake/RmlUi.cmake patches into it, as the static library rmlui_sdl_gpu. It
# loads pictures through SDL3_image (cmake/SDL_image.cmake). Included after
# cmake/RmlUi.cmake, cmake/SDL.cmake and cmake/SDL_image.cmake.
include_guard(GLOBAL)

add_library(rmlui_sdl_gpu STATIC
    ${RmlUi_SOURCE_DIR}/Backends/RmlUi_Renderer_SDL_GPU.cpp
    ${RmlUi_SOURCE_DIR}/Backends/RmlUi_Renderer_SDL_GPU.h
)
target_include_directories(rmlui_sdl_gpu SYSTEM PUBLIC ${RmlUi_SOURCE_DIR}/Backends)
target_compile_features(rmlui_sdl_gpu PUBLIC cxx_std_23)
target_link_libraries(rmlui_sdl_gpu PUBLIC RmlUi::Core SDL3::SDL3-static PRIVATE SDL3_image::SDL3_image)
set_target_properties(rmlui_sdl_gpu PROPERTIES FOLDER external)
