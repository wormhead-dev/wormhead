# SPDX-License-Identifier: GPL-3.0-or-later
# wh-controls's libFuzzer targets.
foreach(target bindings_text edges focus produce)
    add_executable(wh-controls-${target}-fuzz ${target}_fuzz.cc)
    wh_warnings(wh-controls-${target}-fuzz)
    wh_source_groups(wh-controls-${target}-fuzz)
    target_link_libraries(wh-controls-${target}-fuzz PRIVATE wh-controls)
    target_link_options(wh-controls-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
