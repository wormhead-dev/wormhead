# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-steam-tests
    app_folders_tests.cc
    vdf_tests.cc
)
# The VDF reader is the library's own, in src/.
target_include_directories(wh-app-steam-tests PRIVATE $<TARGET_PROPERTY:wh-app-steam,SOURCE_DIR>/src)
target_link_libraries(wh-app-steam-tests PRIVATE wh-app-steam wh-app-utils wh-test-support)
wh_warnings(wh-app-steam-tests)
wh_source_groups(wh-app-steam-tests)
catch_discover_tests(wh-app-steam-tests TEST_PREFIX "app-steam: " DISCOVERY_MODE PRE_TEST)
