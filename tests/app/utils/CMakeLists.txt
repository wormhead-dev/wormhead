# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-utils-tests
    background_tests.cc
    utf8_tests.cc
    windows_1252_tests.cc
)
target_link_libraries(wh-app-utils-tests PRIVATE wh-app-utils wh-test-support)
wh_warnings(wh-app-utils-tests)
wh_source_groups(wh-app-utils-tests)
catch_discover_tests(wh-app-utils-tests TEST_PREFIX "app-utils: " DISCOVERY_MODE PRE_TEST)
