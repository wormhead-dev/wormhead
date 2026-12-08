# SPDX-License-Identifier: GPL-3.0-or-later
# wh-app-gpu-test-support: what the tests that draw on a GPU share, the app's
# among them, included as <support/gpu_support.hh>, and a frame drawn
# offscreen and read back, <support/offscreen.hh>. A library of its own
# beside wh-test-support, because it links wh-app-sdl.
add_library(wh-app-gpu-test-support STATIC
    gpu_support.cc
    include/support/gpu_support.hh
    include/support/offscreen.hh
    offscreen.cc
)
target_include_directories(wh-app-gpu-test-support PUBLIC include)
target_link_libraries(wh-app-gpu-test-support PUBLIC wh-app-sdl wh-test-support)
wh_warnings(wh-app-gpu-test-support)
wh_source_groups(wh-app-gpu-test-support)
