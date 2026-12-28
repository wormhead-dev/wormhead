# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-core-tests
    app_access.hh
    app_sound_tests.cc
    app_tests.cc
    command_line_tests.cc
    controls/control_question_tests.cc
    controls/control_rows_tests.cc
    frame_pace_tests.cc
    game_files_tests.cc
    logging_tests.cc
    match/match_maps_tests.cc
    match/offline_match_tests.cc
    match/replay_maps_tests.cc
    minimized_wake_tests.cc
    online/game_schemes_tests.cc
    online/host_game_tests.cc
    online/join_end_text_tests.cc
    online/join_games_tests.cc
    online/joined_game_tests.cc
    online/lobby_start_tests.cc
    online/online_match_tests.cc
    online/refusal_text_tests.cc
    overlays/fallback_notices_tests.cc
    overlays/match_mark_tests.cc
    overlays/simultaneous_hud_tests.cc
    overlays/toast_tests.cc
    pages/add_team_page_tests.cc
    pages/controls_page_tests.cc
    pages/field_text_tests.cc
    pages/hints_page_tests.cc
    pages/host_game_page_tests.cc
    pages/join_game_page_tests.cc
    pages/lobby_page_tests.cc
    pages/lobby_rounds_tests.cc
    pages/map_editor_page_tests.cc
    pages/map_files_page_tests.cc
    pages/map_library_page_tests.cc
    pages/match_map_page_tests.cc
    pages/match_setup_page_tests.cc
    pages/replays_page_tests.cc
    pages/scheme_rules_page_tests.cc
    pages/scheme_texts_tests.cc
    pages/scheme_weapons_page_tests.cc
    pages/scheme_window_page_tests.cc
    pages/sections_page_tests.cc
    pages/settings_page_tests.cc
    pages/team_editor_page_tests.cc
    pages/team_steps_tests.cc
    pages/team_texts_tests.cc
    pages/weapon_names_tests.cc
    pages/welcome_page_tests.cc
    screens/immediate_matches_tests.cc
    screens/immediate_rounds_tests.cc
    screens/loop_rig.hh
    screens/match_exit_tests.cc
    screens/match_screen_tests.cc
    screens/match_zoom_tests.cc
    screens/menu_screen_tests.cc
    screens/menu_world_tests.cc
    screens/porthole_tests.cc
    screens/simultaneous_round_loop_tests.cc
    screens/stage_place_tests.cc
    screens/stage_view_tests.cc
    screens/wheel_notches_tests.cc
    screens/world_picture_tests.cc
    settings_tests.cc
    update_notice_tests.cc
    version_tests.cc
)
target_include_directories(wh-app-core-tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:wh-app-core,SOURCE_DIR>/src
            $<TARGET_PROPERTY:wh-app-gpu,SOURCE_DIR>/src)
target_link_libraries(wh-app-core-tests
    PRIVATE wh-app-core wh-app-gpu-test-support wh-app-menu wh-app-gpu wh-app-rmlui wh-app-ui wh-app-update wh-app-utils
            wh-app-rmlui-test-support wh-app-wormnet-test-support wh-assets wh-audio wh-filesystem wh-match-setup wh-renderer wh-renderer-gpu
            wh-test-support spdlog::spdlog)
# The recordings the repository holds, which play on a game folder the tests
# write, and the version the configure step read, which build_version() names.
target_compile_definitions(wh-app-core-tests
    PRIVATE WH_PROTOCOL_DATASET_DIR="${PROJECT_SOURCE_DIR}/tests/protocol/dataset"
            WH_CONFIGURED_VERSION="${WH_VERSION}")
wh_warnings(wh-app-core-tests)
wh_source_groups(wh-app-core-tests)
# The app opens its fonts and its pages from beside the executable.
wh_app_files(wh-app-core-tests)
# The timeout keeps a hung swapchain wait from blocking the suite.
catch_discover_tests(wh-app-core-tests TEST_PREFIX "app-core: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})

# The version's build steps, which no C++ test reaches: cmake/ReadVersion.cmake
# and cmake/WriteVersion.cmake in git repositories the tests make, and the
# app's --version.
if(GIT_EXECUTABLE)
    add_test(NAME "app-core: the version is the greatest release tag's, in a checkout or an archive"
             COMMAND ${CMAKE_COMMAND} -DGIT=${GIT_EXECUTABLE} -DSCRIPT=${PROJECT_SOURCE_DIR}/cmake/ReadVersion.cmake
                     -DARCHIVED=${PROJECT_SOURCE_DIR}/cmake/archive-version.txt
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/read-version-test
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/read_version_test.cmake)
    add_test(NAME "app-core: the build names its commit, and marks changed tracked files"
             COMMAND ${CMAKE_COMMAND} -DGIT=${GIT_EXECUTABLE} -DSCRIPT=${PROJECT_SOURCE_DIR}/cmake/WriteVersion.cmake
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/write-version-test
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/write_version_test.cmake)
endif()
# Building the tests builds the app too, so this run never finds it missing.
add_dependencies(wh-app-core-tests wormhead)
add_test(NAME "app-core: wormhead --version prints the version and stops"
         COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_FILE:wormhead> -DVERSION=${WH_VERSION}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/app_version_test.cmake)
