# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-gpu-tests
    bloom_pass_tests.cc
    cpu_picture_tests.cc
    gpu_renderer_tests.cc
    lens_tests.cc
    light_words_tests.cc
    palette_rows_tests.cc
    particle_words_tests.cc
    presenter_tests.cc
    screen_picture_tests.cc
    shader_linkage_tests.cc
    terrain_mask_tests.cc
    tile_list_tests.cc
    under_copies_tests.cc
    zoom_canvas_tests.cc
)
target_include_directories(wh-app-gpu-tests PRIVATE $<TARGET_PROPERTY:wh-app-gpu,SOURCE_DIR>/src)
target_link_libraries(wh-app-gpu-tests PRIVATE wh-app-gpu wh-app-gpu-test-support wh-test-support)
wh_warnings(wh-app-gpu-tests)
wh_source_groups(wh-app-gpu-tests)
# The timeout keeps a hung GPU wait from blocking the suite.
catch_discover_tests(wh-app-gpu-tests TEST_PREFIX "app-gpu: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
