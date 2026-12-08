# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-menu-tests
    menu_action_tests.cc
    menu_tests.cc
)
target_link_libraries(wh-app-menu-tests PRIVATE wh-app-menu wh-test-support)
wh_warnings(wh-app-menu-tests)
wh_source_groups(wh-app-menu-tests)
catch_discover_tests(wh-app-menu-tests TEST_PREFIX "app-menu: " DISCOVERY_MODE PRE_TEST)
