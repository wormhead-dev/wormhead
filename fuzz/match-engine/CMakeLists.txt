# SPDX-License-Identifier: GPL-3.0-or-later
# wh-match-engine's libFuzzer targets. They share the tests' helpers
# (<support/x.hh>) but not Catch2.
foreach(target hidden_script network_frame rejoin_point)
    add_executable(wh-match-engine-${target}-fuzz ${target}_fuzz.cc)
    target_include_directories(wh-match-engine-${target}-fuzz PRIVATE ${PROJECT_SOURCE_DIR}/tests/support/include)
    wh_warnings(wh-match-engine-${target}-fuzz)
    wh_source_groups(wh-match-engine-${target}-fuzz)
    target_link_libraries(wh-match-engine-${target}-fuzz PRIVATE wh-match-engine)
    target_link_options(wh-match-engine-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
