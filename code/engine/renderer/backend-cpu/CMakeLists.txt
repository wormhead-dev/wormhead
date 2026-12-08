# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer-cpu: the CPU backend of wh-renderer. WA.exe's display driver
# draws on an 8-bit back buffer in memory, every pixel as WA.exe draws it, so
# its frames are WA.exe's own.
add_library(wh-renderer-cpu STATIC
    include/wh/renderer/cpu/backend.hh
    include/wh/renderer/cpu/surface_raster.hh
    src/backend.cc
    src/surface_raster.cc
)
target_include_directories(wh-renderer-cpu PUBLIC include)
target_compile_features(wh-renderer-cpu PUBLIC cxx_std_23)
target_link_libraries(wh-renderer-cpu PUBLIC wh-math wh-renderer)
wh_warnings(wh-renderer-cpu)
wh_source_groups(wh-renderer-cpu)
