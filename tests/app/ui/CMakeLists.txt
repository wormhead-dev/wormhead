# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-ui-tests
    sound_tests.cc
    ui_input_tests.cc
)
target_link_libraries(wh-app-ui-tests PRIVATE wh-app-ui wh-test-support)
wh_warnings(wh-app-ui-tests)
wh_source_groups(wh-app-ui-tests)
catch_discover_tests(wh-app-ui-tests TEST_PREFIX "app-ui: " DISCOVERY_MODE PRE_TEST)
