# SPDX-License-Identifier: GPL-3.0-or-later
# wh-shopper-map-generator's tests: its tools on lands made by hand (the
# library's private headers, from its src/), and whole maps by their checksums.
add_executable(wh-shopper-map-generator-tests
    canvas_tests.cc
    crate_landings_tests.cc
    land_drawing.hh
    land_measures_tests.cc
    land_regions_tests.cc
    openings_tests.cc
    shopper_map_tests.cc
    style_bounds_tests.cc
    weighted_tests.cc
)
target_link_libraries(wh-shopper-map-generator-tests PRIVATE wh-shopper-map-generator wh-math wh-assets wh-zlib wh-test-support)
target_include_directories(wh-shopper-map-generator-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:wh-shopper-map-generator,SOURCE_DIR>/src)
wh_warnings(wh-shopper-map-generator-tests)
wh_source_groups(wh-shopper-map-generator-tests)
catch_discover_tests(wh-shopper-map-generator-tests TEST_PREFIX "wh-shopper-map-generator: " DISCOVERY_MODE PRE_TEST)
