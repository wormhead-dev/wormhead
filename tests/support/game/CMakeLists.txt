# SPDX-License-Identifier: GPL-3.0-or-later
# wh-app-game-test-support: what the tests of a match in the app share, the
# game library's own and the app core's. The tests' way into a match, included
# as <support/match_access.hh>, and a simultaneous online match of several
# machines in one process, <support/rounds_rig.hh>.
# A library of its own beside wh-test-support, because it links wh-app-game.
# It reaches a match through its test::MatchAccess friend, and hands on the
# library's private headers, where the rounds the friend gives are declared.
# Its own source reads the match as it plays, whose header names what the
# library links for itself: those are linked here too, privately.
add_library(wh-app-game-test-support STATIC
    include/support/match_access.hh
    include/support/rounds_rig.hh
    match_access.cc
)
target_include_directories(wh-app-game-test-support
    PUBLIC include $<TARGET_PROPERTY:wh-app-game,SOURCE_DIR>/src)
target_link_libraries(wh-app-game-test-support
    PUBLIC wh-app-game wh-assets wh-controls wh-match-setup wh-protocol wh-sim wh-test-support
    PRIVATE wh-app-sound wh-app-utils wh-audio wh-ids wh-match-engine wh-math wh-renderer-cpu
            wh-renderer-match-view spdlog::spdlog)
wh_warnings(wh-app-game-test-support)
wh_source_groups(wh-app-game-test-support)
