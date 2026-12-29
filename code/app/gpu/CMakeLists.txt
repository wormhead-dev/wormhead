# SPDX-License-Identifier: GPL-3.0-or-later
# The match drawn by the GPU: wh-renderer-gpu's ops through SDL_GPU into an
# index target, or a picture the CPU drew copied into one, shown in colour on
# the screen; and a colour picture of the screen kept and shown again through
# a lens. The shaders are compiled into src/shader_code.cc by
# shaders/compile_shaders.py, so the build needs no shader tools.
add_library(wh-app-gpu STATIC
    include/wh/gpu/cpu_picture.hh
    include/wh/gpu/frame_effects.hh
    include/wh/gpu/gpu_renderer.hh
    include/wh/gpu/lens.hh
    include/wh/gpu/presenter.hh
    include/wh/gpu/screen_picture.hh
    include/wh/gpu/zoom_canvas.hh
    src/colour/bloom_pass.cc
    src/colour/bloom_pass.hh
    src/colour/colour_pass.cc
    src/colour/colour_pass.hh
    src/colour/colour_picture.cc
    src/colour/colour_picture.hh
    src/colour/effect_words.cc
    src/colour/effect_words.hh
    src/colour/light_words.cc
    src/colour/light_words.hh
    src/colour/particle_words.cc
    src/colour/particle_words.hh
    src/colour/radiance_cascades.cc
    src/colour/radiance_cascades.hh
    src/colour/sky_grid.cc
    src/colour/sky_grid.hh
    src/colour/terrain_mask.cc
    src/colour/terrain_mask.hh
    src/colour/tile_list.cc
    src/colour/tile_list.hh
    src/cpu_picture.cc
    src/gpu_renderer.cc
    src/index_texture.cc
    src/index_texture.hh
    src/lens.cc
    src/packing.hh
    src/palette_rows.cc
    src/palette_rows.hh
    src/pipelines.cc
    src/pipelines.hh
    src/presenter.cc
    src/screen_picture.cc
    src/shader_code.cc
    src/shader_code.hh
    src/under_copies.cc
    src/under_copies.hh
    src/zoom_canvas.cc
)
target_include_directories(wh-app-gpu PUBLIC include PRIVATE src)
target_compile_features(wh-app-gpu PUBLIC cxx_std_23)
target_link_libraries(wh-app-gpu PUBLIC wh-renderer wh-renderer-gpu wh-app-sdl PRIVATE wh-assets)
wh_warnings(wh-app-gpu)
wh_source_groups(wh-app-gpu)
