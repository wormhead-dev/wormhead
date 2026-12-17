# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer-gpu's tests. The recorder's answers, and what the op raster
# draws from its ops, are checked against the CPU backend's raster
# (wh-renderer-cpu).
add_executable(wh-renderer-gpu-tests
    bloom_tests.cc
    effects_tests.cc
    layers_tests.cc
    lighting_tests.cc
    op_raster_tests.cc
    particles_tests.cc
    recorder_tests.cc
    replay_tests.cc
)
target_link_libraries(wh-renderer-gpu-tests PRIVATE wh-renderer-gpu wh-renderer-cpu wh-test-support)
wh_warnings(wh-renderer-gpu-tests)
wh_source_groups(wh-renderer-gpu-tests)
catch_discover_tests(wh-renderer-gpu-tests TEST_PREFIX "wh-renderer-gpu: " DISCOVERY_MODE PRE_TEST)
