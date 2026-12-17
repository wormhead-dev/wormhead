# SPDX-License-Identifier: GPL-3.0-or-later
# wh-audio's tests: one file per module, in the library's areas.
add_executable(wh-audio-tests
    bank/classic_bank_tests.cc
    bank/pcm_tests.cc
    classic/ambience_tests.cc
    classic/classic_director_tests.cc
    classic/followed_sounds_tests.cc
    classic/stereo_tests.cc
    classic/voice_pool_tests.cc
    director/match_view_tests.cc
    director/renumbering_tests.cc
    director/rollback_sounds_tests.cc
    frontend/button_sounds_tests.cc
    frontend/menu_loop_tests.cc
    frontend/previews_tests.cc
    mixer/levels_tests.cc
    mixer/mixer_tests.cc
    music/music_player_tests.cc
)
target_include_directories(wh-audio-tests PRIVATE $<TARGET_PROPERTY:wh-audio,SOURCE_DIR>/src)
target_link_libraries(wh-audio-tests PRIVATE wh-audio wh-test-support)
wh_warnings(wh-audio-tests)
wh_source_groups(wh-audio-tests)
catch_discover_tests(wh-audio-tests TEST_PREFIX "wh-audio: " DISCOVERY_MODE PRE_TEST)
