# SPDX-License-Identifier: GPL-3.0-or-later
# wh-sim's tests: one file per module, in the library's areas. They link
# wh-match-setup for the match the tests set up from a game folder they write
# (support/synthetic_match.hh).
add_executable(wh-sim-tests
    checksum/match_checksum_tests.cc
    checksum/sync_hash_tests.cc
    checksum/sync_stream_reader_tests.cc
    checksum/sync_stream_tests.cc
    match/fuzz_seeds_tests.cc
    effects/effects_tests.cc
    manager/lines_tests.cc
    manager/reaction_marks_tests.cc
    manager/crate_drop_tests.cc
    manager/manager_cues_tests.cc
    manager/manager_frame_tests.cc
    manager/manager_sound_tests.cc
    manager/manager_tests.cc
    manager/manager_update_tests.cc
    manager/rising_water_tests.cc
    manager/standings_tests.cc
    manager/scales_tests.cc
    manager/turn_end_tests.cc
    manager/turn_start_tests.cc
    match/camera_sites_tests.cc
    match/camera_tests.cc
    match/events_tests.cc
    match/handles_tests.cc
    match/immediate_shots_tests.cc
    match/instant_replay_tests.cc
    match/local_request_tests.cc
    match/object_random_tests.cc
    match/presence_tests.cc
    match/simultaneous_turns_tests.cc
    match/recorded_matches_tests.cc
    match/recording_tests.cc
    match/registry_tests.cc
    match/reload_tests.cc
    match/round_gate_tests.cc
    match/round_results_tests.cc
    match/setup_recordings_tests.cc
    match/spawn_keys_tests.cc
    match/step_tests.cc
    messages/payload_tests.cc
    objects/crate_tests.cc
    objects/mine_tests.cc
    objects/fire_tests.cc
    objects/oil_drum_tests.cc
    objects/drop_point_tests.cc
    objects/gas_cloud_tests.cc
    objects/gravestone_tests.cc
    objects/strike_worm_tests.cc
    objects/timed_charge_tests.cc
    setup/landscape_setup_tests.cc
    setup/match_world_tests.cc
    setup/setup_types_tests.cc
    setup/version_compat_flags_tests.cc
    setup/finalize_tests.cc
    setup/alliance_rows_tests.cc
    setup/collision_shapes_tests.cc
    setup/compat_overrides_tests.cc
    setup/scheme_expansion_tests.cc
    setup/target_images_tests.cc
    setup/team_selection_tests.cc
    setup/land_limits_tests.cc
    setup/map_border_tests.cc
    setup/match_bags_tests.cc
    setup/participant_traits_tests.cc
    setup/weapon_table_tests.cc
    setup/match_objects_tests.cc
    setup/next_round_tests.cc
    effects/decor_construct_tests.cc
    manager/event_listener_construct_tests.cc
    manager/manager_construct_tests.cc
    objects/placed_objects_tests.cc
    worms/worm_axe_tests.cc
    worms/worm_blow_torch_tests.cc
    worms/worm_bungee_tests.cc
    worms/worm_jet_pack_tests.cc
    worms/worm_construct_tests.cc
    worms/worm_placement_tests.cc
    worms/worm_parachute_tests.cc
    worms/worm_rope_tests.cc
    worms/worm_teleport_tests.cc
    worms/worm_tools_tests.cc
    teams/team_roster_build_tests.cc
    stage/object_tree_tests.cc
    stage/slot_list_tests.cc
    stage/stage_tests.cc
    state/match_state_tests.cc
    state/rules_tests.cc
    state/scheme_tests.cc
    state/settings_block_tests.cc
    state/settings_field_tests.cc
    state/shot_looks_tests.cc
    state/state_stream_tests.cc
    state/transient_image_tests.cc
    state/wormhead_rules_tests.cc
    teams/cursor_view_tests.cc
    teams/team_cursor_tests.cc
    teams/team_effects_tests.cc
    teams/team_records_tests.cc
    teams/team_sound_tests.cc
    teams/team_tests.cc
    weapons/air_strike_tests.cc
    weapons/arrow_tests.cc
    weapons/baseball_bat_tests.cc
    weapons/dragon_ball_tests.cc
    weapons/gunfire_tests.cc
    weapons/homing_shot_tests.cc
    weapons/launch_tests.cc
    weapons/melee_tests.cc
    weapons/projectile_tests.cc
    weapons/projectile_sound_tests.cc
    weapons/traits_tests.cc
    weapons/walking_shot_tests.cc
    world/collision_tests.cc
    world/crater_tests.cc
    world/entities_tests.cc
    world/entity_sound_tests.cc
    world/girder_tests.cc
    world/explosions_tests.cc
    world/landscape_entity_tests.cc
    world/look_ahead_tests.cc
    world/line_tests.cc
    world/physics_tests.cc
    world/responses_tests.cc
    world/terrain_undo_tests.cc
    world/wind_field_tests.cc
    worms/animation_tests.cc
    worms/idle_animations_tests.cc
    worms/worm_actions_tests.cc
    worms/worm_death_tests.cc
    worms/worm_drill_tests.cc
    worms/worm_fire_punch_tests.cc
    worms/worm_kamikaze_tests.cc
    worms/worm_frame_tests.cc
    worms/worm_physics_tests.cc
    worms/worm_presentation_tests.cc
    worms/worm_pickup_tests.cc
    worms/worm_sound_tests.cc
    worms/worm_state_tests.cc
    worms/worm_tests.cc
    worms/worm_turn_tests.cc
    worms/worm_weapons_tests.cc
)
# The tests reach the library's private headers.
target_include_directories(wh-sim-tests PRIVATE $<TARGET_PROPERTY:wh-sim,SOURCE_DIR>/src)
# The fuzz seeds the seed writer writes; the recorded matches it reads come
# from WH_RECORDINGS_DIR.
target_compile_definitions(wh-sim-tests PRIVATE WH_SIM_FUZZ_DIR="${WH_FUZZ_DIR}/sim")
target_link_libraries(wh-sim-tests PRIVATE wh-sim wh-match-setup wh-test-support)
wh_warnings(wh-sim-tests)
wh_source_groups(wh-sim-tests)
# GCC 16 at -O3 reports a "potential null pointer dereference" in the
# defaulted comparisons of structs holding vectors once Catch2's assertions
# inline them (an empty vector's null data, never dereferenced): a false
# positive, so the tests alone build without that one warning under GCC.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(wh-sim-tests PRIVATE -Wno-null-dereference)
endif()
catch_discover_tests(wh-sim-tests TEST_PREFIX "wh-sim: " DISCOVERY_MODE PRE_TEST)
