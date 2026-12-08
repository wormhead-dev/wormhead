# SPDX-License-Identifier: GPL-3.0-or-later
# wh-ids's tests: one file per header.
add_executable(wh-ids-tests
    ascii_tests.cc
    sound_ids_tests.cc
    sound_tests.cc
    sprite_ids_tests.cc
    version_mode_tests.cc
    weapon_icons_tests.cc
    weapon_tests.cc
)
target_link_libraries(wh-ids-tests PRIVATE wh-ids wh-test-support)
wh_warnings(wh-ids-tests)
wh_source_groups(wh-ids-tests)
catch_discover_tests(wh-ids-tests TEST_PREFIX "wh-ids: " DISCOVERY_MODE PRE_TEST)
