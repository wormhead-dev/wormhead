# SPDX-License-Identifier: GPL-3.0-or-later
# wh-match-engine's tests: one file per module, and the matches WA.exe played live
# from key scripts (the recordings, WH_RECORDINGS_DIR, and their scripts in
# tests/support/fixtures) played again through wh-controls. WA.exe's
# offline replays (the installed game, WA_GAME_DIR), set up again through
# wh-match-setup, and the players' replays' consecutive rounds
# (WH_REPLAYS_DIR) are read where they are set.
add_executable(wh-match-engine-tests
    hidden_script_tests.cc
    live_match_tests.cc
    load_progress_tests.cc
    network_match_tests.cc
    next_round_tests.cc
    offline_replay_tests.cc
    parity_tests.cc
    playback_tests.cc
    recorded_steps_tests.cc
    rejoin_point_tests.cc
    recording_tests.cc
    replay_checks_tests.cc
    replay_steps_tests.cc
    round_end_tests.cc
    step_feed_tests.cc
    tell_loading_tests.cc
)
target_link_libraries(wh-match-engine-tests PRIVATE wh-match-engine wh-controls wh-match-setup wh-test-support)
target_compile_definitions(wh-match-engine-tests PRIVATE WH_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/support/fixtures")
wh_warnings(wh-match-engine-tests)
wh_source_groups(wh-match-engine-tests)
# GCC 16 at -O3 reports a "potential null pointer dereference" in the
# defaulted comparisons of structs holding vectors once Catch2's assertions
# inline them, as in wh-sim's tests: a false positive.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(wh-match-engine-tests PRIVATE -Wno-null-dereference)
endif()
catch_discover_tests(wh-match-engine-tests TEST_PREFIX "wh-match-engine: " DISCOVERY_MODE PRE_TEST)
