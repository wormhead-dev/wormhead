# SPDX-License-Identifier: GPL-3.0-or-later
# wh-assets' libFuzzer targets. The mission target alone builds its made-up
# built-in schemes with the tests' helpers (<support/x.hh>), not Catch2.
foreach(target builtin_schemes device_sprite dir_archive editor_picture font frontend_graphics image land_builder land language level_objects ltri_picture map mission program_bitmap program_version rle scheme sprite team wav wormhead_rules)
    add_executable(wh-assets-${target}-fuzz ${target}_fuzz.cc)
    wh_warnings(wh-assets-${target}-fuzz)
    wh_source_groups(wh-assets-${target}-fuzz)
    target_link_libraries(wh-assets-${target}-fuzz PRIVATE wh-assets)
    if(target STREQUAL "mission")
        target_include_directories(wh-assets-${target}-fuzz PRIVATE ${PROJECT_SOURCE_DIR}/tests/support/include)
    endif()
    target_link_options(wh-assets-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
