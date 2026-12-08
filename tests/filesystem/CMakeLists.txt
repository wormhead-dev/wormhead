# SPDX-License-Identifier: GPL-3.0-or-later
# wh-filesystem's tests, on a folder each test makes and removes.
add_executable(wh-filesystem-tests
    game_folder_tests.cc
)
target_link_libraries(wh-filesystem-tests PRIVATE wh-filesystem wh-test-support)
wh_warnings(wh-filesystem-tests)
wh_source_groups(wh-filesystem-tests)
catch_discover_tests(wh-filesystem-tests TEST_PREFIX "wh-filesystem: " DISCOVERY_MODE PRE_TEST)
