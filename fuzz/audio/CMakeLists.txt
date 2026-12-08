# SPDX-License-Identifier: GPL-3.0-or-later
# wh-audio's libFuzzer targets.
foreach(target director mixer music sample voice_pool)
    add_executable(wh-audio-${target}-fuzz ${target}_fuzz.cc)
    target_include_directories(wh-audio-${target}-fuzz PRIVATE $<TARGET_PROPERTY:wh-audio,SOURCE_DIR>/src)
    wh_warnings(wh-audio-${target}-fuzz)
    wh_source_groups(wh-audio-${target}-fuzz)
    target_link_libraries(wh-audio-${target}-fuzz PRIVATE wh-audio)
    target_link_options(wh-audio-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
