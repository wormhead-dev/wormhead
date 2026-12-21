# SPDX-License-Identifier: GPL-3.0-or-later
# wh-match-setup's tests: one file per module, matches set up from a game
# folder built in the test, and the pre-match from a replay's header against
# the setup recordings. The installed game, the recordings made in
# WA.exe and the players' replays (WA_GAME_DIR, WH_RECORDINGS_DIR and
# WH_REPLAYS_DIR) are read where they are set.
add_executable(wh-match-setup-tests
    game_data_loader_tests.cc
    game_schemes_tests.cc
    live_request_tests.cc
    match_land_tests.cc
    match_setup_tests.cc
    online_request_tests.cc
    pre_match_tests.cc
    quick_options_tests.cc
    replay_map_tests.cc
    replay_request_tests.cc
    replay_speech_tests.cc
    scheme_rules_tests.cc
    scheme_weapons_tests.cc
    synthetic_game_data_tests.cc
    synthetic_match_tests.cc
    team_speech_tests.cc
    wormhead_rules_tests.cc
)
target_include_directories(wh-match-setup-tests PRIVATE $<TARGET_PROPERTY:wh-match-setup,SOURCE_DIR>/src)
target_link_libraries(wh-match-setup-tests PRIVATE wh-match-setup wh-test-support)
# The protocol's tracked replays.
target_compile_definitions(wh-match-setup-tests PRIVATE WH_PROTOCOL_DATASET_DIR="${PROJECT_SOURCE_DIR}/tests/protocol/dataset")
wh_warnings(wh-match-setup-tests)
wh_source_groups(wh-match-setup-tests)
# GCC 16 at -O3 reports a "potential null pointer dereference" in the
# defaulted comparisons of structs holding vectors once Catch2's assertions
# inline them, as in wh-sim's tests: a false positive.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(wh-match-setup-tests PRIVATE -Wno-null-dereference)
endif()
catch_discover_tests(wh-match-setup-tests TEST_PREFIX "wh-match-setup: " DISCOVERY_MODE PRE_TEST)
