# SPDX-License-Identifier: GPL-3.0-or-later
# wh-renderer's libFuzzer targets. The display driver's target draws on the
# CPU backend (wh-renderer-cpu).
foreach(target drain driver)
    add_executable(wh-renderer-${target}-fuzz ${target}_fuzz.cc)
    target_include_directories(wh-renderer-${target}-fuzz PRIVATE $<TARGET_PROPERTY:wh-renderer,SOURCE_DIR>/src)
    wh_warnings(wh-renderer-${target}-fuzz)
    wh_source_groups(wh-renderer-${target}-fuzz)
    target_link_libraries(wh-renderer-${target}-fuzz PRIVATE wh-renderer wh-renderer-cpu)
    target_link_options(wh-renderer-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
