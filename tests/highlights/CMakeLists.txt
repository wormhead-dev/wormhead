# SPDX-License-Identifier: GPL-3.0-or-later
# wh-highlights' tests: the scoring on facts built by hand, the recorder on a
# match set by hand (wh-sim's TestMatch, from its src/), the analysis on a
# match the tests set up from a game folder they write and record themselves
# (wh-match-setup, support/own_recording.hh), and the recorder and the
# analysis on the matches recorded inside WA.exe (WH_RECORDINGS_DIR).
add_executable(wh-highlights-tests
    analyze_tests.cc
    find_moments_tests.cc
    recorded_match.cc
    recorded_match.hh
    recorder_state_tests.cc
    recorder_tests.cc
)
target_link_libraries(wh-highlights-tests PRIVATE wh-highlights wh-match-setup wh-test-support)
target_include_directories(wh-highlights-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:wh-sim,SOURCE_DIR>/src)
wh_warnings(wh-highlights-tests)
wh_source_groups(wh-highlights-tests)
catch_discover_tests(wh-highlights-tests TEST_PREFIX "wh-highlights: " DISCOVERY_MODE PRE_TEST)
