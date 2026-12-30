# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(wh-app-game-tests
    maps/import_pictures_tests.cc
    maps/map_edit_tests.cc
    maps/match_map_tests.cc
    maps/saved_maps_tests.cc
    maps/shopper_map_tests.cc
    match/chat_host_tests.cc
    match/engine_timing_tests.cc
    match/frame_clock_tests.cc
    match/frame_slew_tests.cc
    match/game_input_tests.cc
    match/loading_scene_tests.cc
    match/match_frame_tests.cc
    match/match_loading_tests.cc
    match/match_statistics_tests.cc
    match/match_teams_tests.cc
    match/match_tests.cc
    match/sound_hooks_tests.cc
    menu/menu_clouds_tests.cc
    menu/menu_scene_tests.cc
    menu/menu_stage_tests.cc
    menu/stage_art_tests.cc
    menu/stage_worm_tests.cc
    recorded_match.hh
    replays/replay_facts_tests.cc
    replays/replay_list_tests.cc
    replays/replay_map_tests.cc
    resources/art_files_tests.cc
    resources/art_pictures_tests.cc
    resources/match_language_tests.cc
    resources/match_resources_tests.cc
    resources/panel_picture_tests.cc
    resources/team_pictures_tests.cc
    rounds/immediate_matches_tests.cc
    rounds/immediate_rounds_tests.cc
    rounds/online_match_tests.cc
    rounds/online_simultaneous_tests.cc
    rounds/recording_stage_tests.cc
    rounds/recording_name_tests.cc
    rounds/round_chance_tests.cc
    rounds/round_controls_tests.cc
    rounds/round_events_tests.cc
    rounds/round_flow_tests.cc
    rounds/round_leavers_tests.cc
    rounds/round_recordings_tests.cc
    rounds/round_utilities_tests.cc
    rounds/match_trace.hh
    rounds/restless_player.hh
    rounds/stage_rig.hh
    schemes/match_scheme_tests.cc
    schemes/user_schemes_tests.cc
    schemes/weapon_icons_tests.cc
    teams/new_team_tests.cc
    teams/own_grave_tests.cc
    teams/random_names_tests.cc
    teams/team_commit_tests.cc
    teams/team_edit_tests.cc
    teams/team_flags_tests.cc
    teams/team_icons_tests.cc
    teams/team_samples_tests.cc
    teams/team_slots_tests.cc
    teams/team_sounds_tests.cc
    teams/team_statistics_tests.cc
    teams/team_store_tests.cc
    world/draw_layers_tests.cc
    world/match_land_tests.cc
    world/match_world_tests.cc
    world/scene_picture_tests.cc
    world/world_raster_tests.cc
)
target_include_directories(wh-app-game-tests
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:wh-app-game,SOURCE_DIR>/src)
# The match and art tests read the installed game (WA_GAME_DIR).
# The map tests write PNG map files with zlib's compress2 and crc32.
target_link_libraries(wh-app-game-tests
    PRIVATE wh-app-game wh-app-sound wh-match-engine wh-match-setup wh-protocol wh-renderer wh-renderer-cpu
            wh-renderer-gpu wh-renderer-match-view wh-assets wh-filesystem wh-ids wh-zlib wh-app-game-test-support
            wh-test-support spdlog::spdlog)
# The recordings the repository holds, which play on a game folder the tests write.
target_compile_definitions(wh-app-game-tests
    PRIVATE WH_PROTOCOL_DATASET_DIR="${PROJECT_SOURCE_DIR}/tests/protocol/dataset")
wh_warnings(wh-app-game-tests)
wh_source_groups(wh-app-game-tests)
catch_discover_tests(wh-app-game-tests TEST_PREFIX "app-game: " DISCOVERY_MODE PRE_TEST
                     PROPERTIES TIMEOUT ${WH_APP_TEST_TIMEOUT})
