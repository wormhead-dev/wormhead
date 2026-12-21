# SPDX-License-Identifier: GPL-3.0-or-later
# wh-match-setup's libFuzzer targets.
foreach(target land_facts wormhead_rules)
    add_executable(wh-match-setup-${target}-fuzz ${target}_fuzz.cc)
    wh_warnings(wh-match-setup-${target}-fuzz)
    wh_source_groups(wh-match-setup-${target}-fuzz)
    target_link_libraries(wh-match-setup-${target}-fuzz PRIVATE wh-match-setup)
    target_link_options(wh-match-setup-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
