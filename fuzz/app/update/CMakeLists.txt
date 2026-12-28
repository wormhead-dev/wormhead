# SPDX-License-Identifier: GPL-3.0-or-later
# wh-app-update's libFuzzer targets. The parsers they call are the library's
# own, in src/.
foreach(target release_json update_url)
    add_executable(wh-app-update-${target}-fuzz ${target}_fuzz.cc)
    target_include_directories(wh-app-update-${target}-fuzz PRIVATE $<TARGET_PROPERTY:wh-app-update,SOURCE_DIR>/src)
    wh_warnings(wh-app-update-${target}-fuzz)
    wh_source_groups(wh-app-update-${target}-fuzz)
    target_link_libraries(wh-app-update-${target}-fuzz PRIVATE wh-app-update)
    target_link_options(wh-app-update-${target}-fuzz PRIVATE ${WH_FUZZER_LINK_OPTIONS})
endforeach()
