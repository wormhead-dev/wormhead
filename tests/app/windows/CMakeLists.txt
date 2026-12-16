# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-windows-tests
    country_tests.cc
    monitors_tests.cc
    registry_tests.cc
    sockets_tests.cc
)
target_link_libraries(wh-app-windows-tests PRIVATE wh-app-windows wh-test-support)
wh_warnings(wh-app-windows-tests)
wh_source_groups(wh-app-windows-tests)
catch_discover_tests(wh-app-windows-tests TEST_PREFIX "app-windows: " DISCOVERY_MODE PRE_TEST)
