# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer's tests: one file per module, in the library's areas. The
# display driver's tests draw through the CPU backend (wh-renderer-cpu).
add_executable(wh-renderer-tests
    art/hud_art_tests.cc
    art/land_art_tests.cc
    art/loading_art_tests.cc
    art/match_art_tests.cc
    art/match_fonts_tests.cc
    art/match_sprites_tests.cc
    art/palette_slots_tests.cc
    art/sky_gradient_tests.cc
    art/ui_palette_tests.cc
    driver/display_driver_scenery_tests.cc
    driver/display_driver_sprites_tests.cc
    driver/display_driver_tests.cc
    frame/indexed_frame_tests.cc
    list/draw_list_tests.cc
    list/queue_record_tests.cc
    list/record_tests.cc
    list/record_text_tests.cc
    palette/hls_tests.cc
    palette/palette_tests.cc
    raster/blit_tests.cc
    raster/clipped_tests.cc
    raster/image_view_tests.cc
    raster/indexed_surface_tests.cc
    raster/lines_tests.cc
    raster/rows_tests.cc
    resolve/drain_tests.cc
    resolve/projection_tests.cc
    resolve/sort_records_tests.cc
)
target_include_directories(wh-renderer-tests PRIVATE $<TARGET_PROPERTY:wh-renderer,SOURCE_DIR>/src)
target_link_libraries(wh-renderer-tests PRIVATE wh-renderer wh-renderer-cpu wh-test-support)
wh_warnings(wh-renderer-tests)
wh_source_groups(wh-renderer-tests)
catch_discover_tests(wh-renderer-tests TEST_PREFIX "wh-renderer: " DISCOVERY_MODE PRE_TEST)
