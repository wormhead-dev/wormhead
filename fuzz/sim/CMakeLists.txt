# SPDX-License-Identifier: GPL-3.0-or-later
# wh-sim's libFuzzer targets.
foreach(target state_stream)
    add_executable(wh-sim-${target}-fuzz ${target}_fuzz.cc)
    wh_warnings(wh-sim-${target}-fuzz)
    wh_source_groups(wh-sim-${target}-fuzz)
    target_link_libraries(wh-sim-${target}-fuzz PRIVATE wh-sim)
    target_link_options(wh-sim-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
