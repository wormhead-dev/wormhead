# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer-gpu: the GPU backend of wh-renderer, with no SDL in it
# (wh-app-gpu draws through SDL_GPU). The display driver's pixel writes are
# recorded as ops (Recorder), in the order it makes them, with the pictures
# they read, for a GPU to draw by WA.exe's rules, marked with the layer each
# draws (layers.hh), and the CPU specification of the effects (effects.hh,
# lighting.hh, particles.hh and bloom.hh).
add_library(wh-renderer-gpu STATIC
    include/wh/renderer/gpu/bloom.hh
    include/wh/renderer/gpu/effects.hh
    include/wh/renderer/gpu/frame_ops.hh
    include/wh/renderer/gpu/layers.hh
    include/wh/renderer/gpu/lighting.hh
    include/wh/renderer/gpu/ops.hh
    include/wh/renderer/gpu/particles.hh
    include/wh/renderer/gpu/recorder.hh
    include/wh/renderer/gpu/texture.hh
    src/bloom.cc
    src/bloom_internal.hh
    src/effects.cc
    src/lighting.cc
    src/particles.cc
    src/recorder.cc
)
target_include_directories(wh-renderer-gpu PUBLIC include)
target_compile_features(wh-renderer-gpu PUBLIC cxx_std_23)
target_link_libraries(wh-renderer-gpu PUBLIC wh-renderer wh-assets PRIVATE wh-math)
wh_warnings(wh-renderer-gpu)
wh_source_groups(wh-renderer-gpu)
