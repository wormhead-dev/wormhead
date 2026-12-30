# SPDX-License-Identifier: GPL-3.0-or-later
# wh-map-generator's tests: its tools on lands made by hand (the library's
# private headers, from its src/), and whole maps by their checksums.
add_executable(wh-map-generator-tests
    canvas_tests.cc
    crate_landings_tests.cc
    land_drawing.hh
    land_measures_tests.cc
    land_regions_tests.cc
    openings_tests.cc
    random_source_tests.cc
    shopper_map_tests.cc
    style_bounds_tests.cc
    weighted_tests.cc
)
target_link_libraries(wh-map-generator-tests PRIVATE wh-map-generator wh-assets wh-zlib wh-test-support)
target_include_directories(wh-map-generator-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:wh-map-generator,SOURCE_DIR>/src)
wh_warnings(wh-map-generator-tests)
wh_source_groups(wh-map-generator-tests)
catch_discover_tests(wh-map-generator-tests TEST_PREFIX "wh-map-generator: " DISCOVERY_MODE PRE_TEST)
