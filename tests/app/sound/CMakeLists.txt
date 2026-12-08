# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-sound-tests
    locked_mixer_tests.cc
    match_sound_tests.cc
    menu_sound_tests.cc
)
target_link_libraries(wh-app-sound-tests PRIVATE wh-app-sound wh-test-support)
wh_warnings(wh-app-sound-tests)
wh_source_groups(wh-app-sound-tests)
catch_discover_tests(wh-app-sound-tests TEST_PREFIX "app-sound: " DISCOVERY_MODE PRE_TEST)
