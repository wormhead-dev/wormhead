# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer-cpu's tests.
add_executable(wh-renderer-cpu-tests
    backend_tests.cc
    surface_raster_tests.cc
)
target_link_libraries(wh-renderer-cpu-tests PRIVATE wh-renderer-cpu wh-test-support)
wh_warnings(wh-renderer-cpu-tests)
wh_source_groups(wh-renderer-cpu-tests)
catch_discover_tests(wh-renderer-cpu-tests TEST_PREFIX "wh-renderer-cpu: " DISCOVERY_MODE PRE_TEST)
