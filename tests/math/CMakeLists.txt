# SPDX-License-Identifier: GPL-3.0-or-later
# wh-math's tests: one file per header.
add_executable(wh-math-tests
    angle_tests.cc
    game_sort_tests.cc
    rand_generator_tests.cc
    distance_tests.cc
    fixed_tests.cc
    random_source_tests.cc
    random_tests.cc
    wind_division_tests.cc
    wrapping_tests.cc
    wide_float_tests.cc
)
target_link_libraries(wh-math-tests PRIVATE wh-math wh-test-support)
wh_warnings(wh-math-tests)
wh_source_groups(wh-math-tests)
catch_discover_tests(wh-math-tests TEST_PREFIX "wh-math: " DISCOVERY_MODE PRE_TEST)
