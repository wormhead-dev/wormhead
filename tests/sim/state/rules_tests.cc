// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sim::Rules: every logic-version cut-off one version before it, at it
// and one past it, against the versions WA.exe tests (each rule's comment in
// rules.hh names where).
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/settings.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string_view>

using namespace wh::sim;

namespace {

using Rule = bool (Rules::*)() const noexcept;

bool holds(Rule rule, std::int32_t version) { return (Rules{version}.*rule)(); }

// A rule that holds from `first` on.
struct From {
    std::string_view name;
    Rule rule;
    std::int32_t first;
};

// A rule that holds from `first` to the version before `end`.
struct Within {
    std::string_view name;
    Rule rule;
    std::int32_t first;
    std::int32_t end;
};

constexpr std::array FROM_RULES{
    // Worms: animations.
    From{"marked_idle_pairs", &Rules::marked_idle_pairs, 95},
    From{"throw_restarts_recoil", &Rules::throw_restarts_recoil, 189},
    // Worms: keys and turns.
    From{"flagged_team_draws_each_frame", &Rules::flagged_team_draws_each_frame, 84},
    From{"jump_key_works_jet_pack_and_parachute", &Rules::jump_key_works_jet_pack_and_parachute, 30},
    From{"jump_wind_up_turns_worm", &Rules::jump_wind_up_turns_worm, -1},
    From{"walk_restarts_on_turn", &Rules::walk_restarts_on_turn, 48},
    From{"walk_stop_can_stick", &Rules::walk_stop_can_stick, 31},
    From{"walk_stop_sticks_only_through_floor", &Rules::walk_stop_sticks_only_through_floor, 32},
    From{"walking_keys_wait_for_flying_rope", &Rules::walking_keys_wait_for_flying_rope, 152},
    From{"resting_swimmer_stops_pickups", &Rules::resting_swimmer_stops_pickups, 315},
    From{"turn_start_sets_target", &Rules::turn_start_sets_target, -1},
    From{"turn_start_keeps_target", &Rules::turn_start_keeps_target, 259},
    From{"dead_worm_lets_go", &Rules::dead_worm_lets_go, 487},
    From{"dead_flying_worm_knocked", &Rules::dead_flying_worm_knocked, 484},
    From{"released_resting_worm_stands", &Rules::released_resting_worm_stands, 487},
    // Worms: weapons.
    From{"flying_rope_allows_weapon_change", &Rules::flying_rope_allows_weapon_change, 26},
    From{"first_flying_rope_blocks_weapon_change", &Rules::first_flying_rope_blocks_weapon_change, 28},
    From{"target_message_checked", &Rules::target_message_checked, -1},
    From{"burst_targets_handle_zero", &Rules::burst_targets_handle_zero, 33},
    From{"fire_turns_worm", &Rules::fire_turns_worm, 29},
    From{"refused_shot_keeps_facing", &Rules::refused_shot_keeps_facing, 48},
    From{"teleport_target_needs_clearance", &Rules::teleport_target_needs_clearance, -1},
    From{"girder_target_must_fit", &Rules::girder_target_must_fit, -1},
    From{"handleless_girder_needs_no_place", &Rules::handleless_girder_needs_no_place, 33},
    From{"targetless_shot_beeps", &Rules::targetless_shot_beeps, 259},
    From{"placing_worm_fires_again", &Rules::placing_worm_fires_again, 448},
    From{"retreat_ignores_fire_key", &Rules::retreat_ignores_fire_key, 487},
    From{"repeat_marks_turn_running", &Rules::repeat_marks_turn_running, 21},
    From{"blow_torch_aims_in_steps", &Rules::blow_torch_aims_in_steps, 56},
    From{"burst_stops_at_shot_limit", &Rules::burst_stops_at_shot_limit, 52},
    From{"surrender_and_skip_go_keep_weapon", &Rules::surrender_and_skip_go_keep_weapon, 101},
    From{"weapon_settings_checked", &Rules::weapon_settings_checked, -1},
    From{"place_asked_again", &Rules::place_asked_again, 175},
    From{"handleless_girder_not_asked_again", &Rules::handleless_girder_not_asked_again, 350},
    From{"empty_burst_without_status", &Rules::empty_burst_without_status, 42},
    From{"empty_burst_goes_on", &Rules::empty_burst_goes_on, 130},
    From{"weapon_away_clears_repeats", &Rules::weapon_away_clears_repeats, 101},
    From{"utility_bit_toggles", &Rules::utility_bit_toggles, 29},
    // Worms: ropes, bungees and hanging.
    From{"stuck_worm_keeps_rope", &Rules::stuck_worm_keeps_rope, 484},
    From{"idle_worm_keeps_rope", &Rules::idle_worm_keeps_rope, 151},
    From{"new_tumble_state", &Rules::new_tumble_state, 77},
    From{"rope_from_exact_position", &Rules::rope_from_exact_position, 107},
    From{"rope_holds_without_fitting", &Rules::rope_holds_without_fitting, 35},
    From{"super_rope_rethrows", &Rules::super_rope_rethrows, 49},
    From{"hanging_fire_checks_weapon", &Rules::hanging_fire_checks_weapon, 2},
    From{"empty_hand_beeps", &Rules::empty_hand_beeps, 462},
    From{"empty_hand_without_status", &Rules::empty_hand_without_status, 43},
    From{"hanging_shot_needs_target", &Rules::hanging_shot_needs_target, 378},
    From{"only_targeted_weapons_need_target", &Rules::only_targeted_weapons_need_target, 385},
    From{"flying_rope_refuses_flung_jump", &Rules::flying_rope_refuses_flung_jump, 49},
    From{"flung_jump_fires_weapon", &Rules::flung_jump_fires_weapon, 385},
    From{"landing_gives_rope_back", &Rules::landing_gives_rope_back, 44},
    From{"flying_rope_survives_landing", &Rules::flying_rope_survives_landing, 494},
    From{"bungee_rest_in_fixed_point", &Rules::bungee_rest_in_fixed_point, 71},
    From{"bungee_drops_through_objects", &Rules::bungee_drops_through_objects, 114},
    From{"bungee_holds_physics", &Rules::bungee_holds_physics, 168},
    // Worms: in the match.
    From{"team_worm_bags", &Rules::team_worm_bags, 93},
    From{"all_tracked_pairs", &Rules::all_tracked_pairs, 59},
    From{"overflowing_distance_misses", &Rules::overflowing_distance_misses, 153},
    From{"surrender_crate_only_shared_weapons", &Rules::surrender_crate_only_shared_weapons, 94},
    From{"surrender_crate_counts_ammo", &Rules::surrender_crate_counts_ammo, 55},
    From{"swimmer_keeps_sideways_speed", &Rules::swimmer_keeps_sideways_speed, 499},
    From{"explosion_spares_teleport", &Rules::explosion_spares_teleport, 217},
    From{"axe_keeps_fall_damage", &Rules::axe_keeps_fall_damage, 144},
    From{"settle_hold_until_released", &Rules::settle_hold_until_released, 217},
    From{"drowned_figure_from_map_bottom", &Rules::drowned_figure_from_map_bottom, 224},
    // Worms: physics.
    From{"drill_starts_falling", &Rules::drill_starts_falling, 53},
    From{"drill_hits_again", &Rules::drill_hits_again, 93},
    From{"drill_hits_again_off_landscape", &Rules::drill_hits_again_off_landscape, 175},
    From{"fall_damage_can_be_off", &Rules::fall_damage_can_be_off, 20},
    From{"fall_excess_by_gravity", &Rules::fall_excess_by_gravity, 29},
    From{"fall_excess_from_8_pixels", &Rules::fall_excess_from_8_pixels, 9},
    From{"fall_damage_by_reciprocal", &Rules::fall_damage_by_reciprocal, 224},
    From{"fall_damage_adds_one", &Rules::fall_damage_adds_one, 19},
    From{"hard_landing_by_gravity", &Rules::hard_landing_by_gravity, 31},
    From{"knocked_worm_is_no_landing", &Rules::knocked_worm_is_no_landing, 93},
    From{"arc_thud_silent", &Rules::arc_thud_silent, 488},
    From{"arc_thud_on_turn", &Rules::arc_thud_on_turn, 489},
    From{"push_by_percent", &Rules::push_by_percent, -2},
    From{"pushed_turn_worm_keeps_moving", &Rules::pushed_turn_worm_keeps_moving, -1},
    From{"pushed_turn_worm_slides", &Rules::pushed_turn_worm_slides, 21},
    From{"thrust_at_any_speed", &Rules::thrust_at_any_speed, 45},
    From{"skim_spares_swimmers", &Rules::skim_spares_swimmers, 484},
    From{"jet_pack_exit_probes_ground", &Rules::jet_pack_exit_probes_ground, 78},
    From{"drowning_swimmer_stays_frozen", &Rules::drowning_swimmer_stays_frozen, 152},
    From{"idle_capture_spares_still_worm", &Rules::idle_capture_spares_still_worm, 130},
    From{"drowning_counted_once", &Rules::drowning_counted_once, 77},
    From{"fire_punch_probes_ground", &Rules::fire_punch_probes_ground, 95},
    From{"kamikaze_exact_position", &Rules::kamikaze_exact_position, 60},
    From{"kamikaze_stops_at_landscape", &Rules::kamikaze_stops_at_landscape, 441},
    // Worms: crates.
    From{"instant_utilities_while_placing", &Rules::instant_utilities_while_placing, 484},
    From{"health_crate_waits_for_damage", &Rules::health_crate_waits_for_damage, 31},
    From{"endless_pickup_named_alone", &Rules::endless_pickup_named_alone, 94},
    From{"russian_pickup_queued", &Rules::russian_pickup_queued, 35},
    From{"collects_every_crate_in_reach", &Rules::collects_every_crate_in_reach, 434},
    // Worms: placing and teleporting.
    From{"clearance_stops_at_896", &Rules::clearance_stops_at_896, -1},
    From{"clearance_search", &Rules::clearance_search, 2},
    From{"clearance_tries_only_point", &Rules::clearance_tries_only_point, 31},
    From{"clearance_passes_border_rows", &Rules::clearance_passes_border_rows, 26},
    From{"clearance_keeps_off_sides", &Rules::clearance_keeps_off_sides, 26},
    From{"clearance_keeps_above_water", &Rules::clearance_keeps_above_water, 31},
    From{"roof_margins_only_when_searching", &Rules::roof_margins_only_when_searching, 53},
    From{"clearance_by_query", &Rules::clearance_by_query, 364},
    From{"teleported_worm_blocked", &Rules::teleported_worm_blocked, 455},
    From{"teleport_probes_ground", &Rules::teleport_probes_ground, 95},
    // Worms: poison.
    From{"poison_taken_once", &Rules::poison_taken_once, 392},
    From{"poison_by_poisoner", &Rules::poison_by_poisoner, 83},
    From{"cure_plays_animation", &Rules::cure_plays_animation, 95},
    From{"cure_animation_only_when_idle", &Rules::cure_animation_only_when_idle, 134},
    // Weapons: launching.
    From{"overload_shows_no_message", &Rules::overload_shows_no_message, 60},
    From{"pellet_from_exact_position", &Rules::pellet_from_exact_position, 107},
    From{"handleless_girder_pops", &Rules::handleless_girder_pops, 33},
    From{"armageddon_camera_only_while_firing", &Rules::armageddon_camera_only_while_firing, 80},
    // Weapons: arrows.
    From{"arrow_passes_gravestones", &Rules::arrow_passes_gravestones, -1},
    From{"starting_arrow_passes_gravestones", &Rules::starting_arrow_passes_gravestones, 20},
    From{"sticking_arrow_passes_gravestones", &Rules::sticking_arrow_passes_gravestones, 7},
    From{"arrow_falls_from_above", &Rules::arrow_falls_from_above, 71},
    // Weapons: projectiles.
    From{"dig_drop_exact", &Rules::dig_drop_exact, 95},
    From{"surfacing_drop_exact", &Rules::surfacing_drop_exact, 399},
    From{"shot_counts_double_times", &Rules::shot_counts_double_times, 210},
    From{"fuse_calls_every_line", &Rules::fuse_calls_every_line, 35},
    From{"last_fuse_line_for_two_sprites", &Rules::last_fuse_line_for_two_sprites, 44},
    From{"steer_at_next_frame", &Rules::steer_at_next_frame, 29},
    From{"explosion_pushes_shots", &Rules::explosion_pushes_shots, 78},
    From{"launched_sheep_not_marked_early", &Rules::launched_sheep_not_marked_early, 496},
    From{"flying_shot_move_clamped", &Rules::flying_shot_move_clamped, 60},
    From{"walking_shot_collects_every_crate", &Rules::walking_shot_collects_every_crate, 434},
    // Manager: weapons and retreats.
    From{"scheme_retreat_floor", &Rules::scheme_retreat_floor, 31},
    From{"knocked_super_worm_keeps_control", &Rules::knocked_super_worm_keeps_control, 371},
    From{"repeating_weapons_keep_retreat", &Rules::repeating_weapons_keep_retreat, 371},
    From{"turn_time_extension_reported", &Rules::turn_time_extension_reported, 484},
    // Manager: messages.
    From{"old_rule_message_ignored", &Rules::old_rule_message_ignored, -1},
    From{"projectile_listener_skips_old_rule_on", &Rules::projectile_listener_skips_old_rule_on, -1},
    From{"explosion_hit_ignored", &Rules::explosion_hit_ignored, 78},
    From{"retreat_blocks_weapon_select", &Rules::retreat_blocks_weapon_select, 487},
    From{"placing_blocks_next_worm", &Rules::placing_blocks_next_worm, 484},
    From{"shown_damage_cuts_waits", &Rules::shown_damage_cuts_waits, 168},
    // Manager: crates.
    From{"shower_lets_physics_settle", &Rules::shower_lets_physics_settle, 484},
    From{"crate_lists_by_team", &Rules::crate_lists_by_team, 406},
    From{"rich_sheep_four_times", &Rules::rich_sheep_four_times, 490},
    // Manager: the frame.
    From{"bars_count_pending_damage", &Rules::bars_count_pending_damage, 224},
    From{"spawn_floor_capped", &Rules::spawn_floor_capped, 287},
    From{"rain_shots_have_team", &Rules::rain_shots_have_team, 101},
    // Manager: the match's start.
    From{"cursors_by_roster", &Rules::cursors_by_roster, 22},
    From{"settling_by_gravity", &Rules::settling_by_gravity, 486},
    // Manager: the turn's update.
    From{"timeout_places_by_respawn", &Rules::timeout_places_by_respawn, 2},
    From{"timeout_ends_dead_worms_turn", &Rules::timeout_ends_dead_worms_turn, 487},
    From{"timeout_told", &Rules::timeout_told, 485},
    From{"placing_holds_utilities", &Rules::placing_holds_utilities, 484},
    From{"placing_uses_delayed_utilities", &Rules::placing_uses_delayed_utilities, 484},
    From{"double_time_up_to_limit", &Rules::double_time_up_to_limit, 494},
    From{"double_time_lengthens_retreat", &Rules::double_time_lengthens_retreat, 210},
    From{"double_time_spares_long_turns", &Rules::double_time_spares_long_turns, 43},
    From{"gravity_restored", &Rules::gravity_restored, 29},
    From{"turn_end_steps_phase", &Rules::turn_end_steps_phase, 92},
    From{"water_rise_needs_amount", &Rules::water_rise_needs_amount, 121},
    From{"nuclear_poison_bit_4", &Rules::nuclear_poison_bit_4, 168},
    From{"controlled_worm_keeps_turn", &Rules::controlled_worm_keeps_turn, 231},
    // Manager: teams.
    From{"scales_share_by_living_alliances", &Rules::scales_share_by_living_alliances, 44},
    From{"scales_walk_scheme_alliances", &Rules::scales_walk_scheme_alliances, 57},
    From{"healthless_standings_kept", &Rules::healthless_standings_kept, 54},
    From{"lone_alliance_plays_on", &Rules::lone_alliance_plays_on, 52},
    From{"reaction_set_3_clears_queue", &Rules::reaction_set_3_clears_queue, 107},
    From{"worm_select_needs_two_worms", &Rules::worm_select_needs_two_worms, -1},
    From{"conditional_reaction_marks", &Rules::conditional_reaction_marks, 35},
    // Objects: crates and drop points.
    From{"sheep_launcher_is_sheep", &Rules::sheep_launcher_is_sheep, 490},
    From{"crate_drop_points_sampled", &Rules::crate_drop_points_sampled, -1},
    From{"drop_points_see_floating_worms", &Rules::drop_points_see_floating_worms, 38},
    From{"drop_points_by_strides", &Rules::drop_points_by_strides, 56},
    From{"drop_points_clear_diamonds", &Rules::drop_points_clear_diamonds, 44},
    From{"fallback_waits_above_map", &Rules::fallback_waits_above_map, 42},
    From{"respawn_above_lowest", &Rules::respawn_above_lowest, 43},
    From{"strike_worm_collects_every_crate", &Rules::strike_worm_collects_every_crate, 434},
    // Objects: fires.
    From{"timeless_fire_lit", &Rules::timeless_fire_lit, 52},
    From{"spreading_fire_cooled", &Rules::spreading_fire_cooled, 60},
    From{"fire_fine_steps", &Rules::fire_fine_steps, 487},
    From{"fire_places_saturate", &Rules::fire_places_saturate, 392},
    From{"fire_heat_saturates", &Rules::fire_heat_saturates, 427},
    From{"fire_heated_by_own_alliance", &Rules::fire_heated_by_own_alliance, 308},
    // Objects: mines and drums.
    From{"arming_mine_rubs", &Rules::arming_mine_rubs, 61},
    From{"mine_checks_by_phase", &Rules::mine_checks_by_phase, 29},
    From{"mine_takes_team_on_any_phasing", &Rules::mine_takes_team_on_any_phasing, 486},
    From{"dud_mine_untriggered", &Rules::dud_mine_untriggered, 31},
    From{"drum_keeps_setter", &Rules::drum_keeps_setter, 486},
    // Teams: the roster and the turn.
    From{"names_by_strncpy", &Rules::names_by_strncpy, 10},
    From{"empty_weapons_keep_delays", &Rules::empty_weapons_keep_delays, 406},
    From{"computer_team_chooses_weapon", &Rules::computer_team_chooses_weapon, -2},
    From{"switched_worm_reselects", &Rules::switched_worm_reselects, 487},
    From{"delays_count_alliance_turns", &Rules::delays_count_alliance_turns, 301},
    From{"freed_weapons_need_ammo", &Rules::freed_weapons_need_ammo, 413},
    From{"freed_weapons_line_queued", &Rules::freed_weapons_line_queued, 35},
    From{"placement_turn_end_short", &Rules::placement_turn_end_short, 24},
    From{"blocked_worm_holds_physics", &Rules::blocked_worm_holds_physics, 455},
    From{"done_weapon_sets_target_handle", &Rules::done_weapon_sets_target_handle, 357},
    From{"team_seen_by_own_slot", &Rules::team_seen_by_own_slot, 131},
    // Teams: weapons and the cursor.
    From{"weapon_choice_checked", &Rules::weapon_choice_checked, -1},
    From{"utilities_not_chosen", &Rules::utilities_not_chosen, 484},
    From{"delays_hold_while_placing", &Rules::delays_hold_while_placing, 484},
    From{"select_worm_needs_two", &Rules::select_worm_needs_two, -2},
    From{"used_rope_frees_choice", &Rules::used_rope_frees_choice, 29},
    From{"targets_checked", &Rules::targets_checked, -1},
    From{"knocked_super_worm_keeps_cursor", &Rules::knocked_super_worm_keeps_cursor, 385},
    From{"unplaced_target_beeps", &Rules::unplaced_target_beeps, 469},
    From{"unbordered_cursor_to_top", &Rules::unbordered_cursor_to_top, 42},
    From{"girder_above_water", &Rules::girder_above_water, 252},
    From{"girder_reach_from_middle", &Rules::girder_reach_from_middle, 31},
    // Teams: messages.
    From{"cursor_way_checked", &Rules::cursor_way_checked, -1},
    From{"position_lock_to_worm", &Rules::position_lock_to_worm, -1},
    From{"surrender_leaves_water", &Rules::surrender_leaves_water, 245},
    From{"done_worm_blocks_next_worm", &Rules::done_worm_blocks_next_worm, 487},
    From{"no_next_worm_no_error", &Rules::no_next_worm_no_error, 491},
    From{"timeout_takes_owed_ammo", &Rules::timeout_takes_owed_ammo, 487},
    // Wormhead.
    From{"wormhead", &Rules::wormhead, 0x10000},
    // World: moving and colliding.
    From{"probe_by_collision", &Rules::probe_by_collision, 24},
    From{"slide_saturates", &Rules::slide_saturates, 196},
    From{"move_saturates", &Rules::move_saturates, 60},
    From{"drowned_entities_sink", &Rules::drowned_entities_sink, 8},
    From{"drowned_layer_12_sinks", &Rules::drowned_layer_12_sinks, 35},
    From{"floater_drowns_at_floor", &Rules::floater_drowns_at_floor, 224},
    From{"physics_moves_each_once", &Rules::physics_moves_each_once, 441},
    From{"wall_slip_asks_blockers", &Rules::wall_slip_asks_blockers, 434},
    // World: the landscape and explosions.
    From{"crater_own_disc", &Rules::crater_own_disc, 6},
    From{"explosion_reports_kept", &Rules::explosion_reports_kept, 78},
    From{"girder_ignores_list_13", &Rules::girder_ignores_list_13, 484},
    // World: lines.
    From{"line_loses_hold", &Rules::line_loses_hold, 107},
    From{"bungee_line_skips_anchor", &Rules::bungee_line_skips_anchor, 114},
    From{"unwrap_needs_room", &Rules::unwrap_needs_room, 31},
    From{"wrap_flag_by_heading", &Rules::wrap_flag_by_heading, 107},
    From{"level_wrap_flag_by_direction", &Rules::level_wrap_flag_by_direction, 168},
    From{"wrap_direction_shifted_up", &Rules::wrap_direction_shifted_up, 336},
    From{"line_wakes_resting", &Rules::line_wakes_resting, 41},
    // Setup: the request and the teams.
    From{"team_names_parsed", &Rules::team_names_parsed, 10},
    // Setup: the scheme's expansion.
    From{"family_4_second_bucket", &Rules::family_4_second_bucket, 82},
    From{"team_weapons_four_stores_dropped", &Rules::team_weapons_four_stores_dropped, -2},
    From{"strengths_by_ten", &Rules::strengths_by_ten, -2},
    From{"strength_bytes_unset", &Rules::strength_bytes_unset, -2},
    From{"fuse_minimum_from_scheme", &Rules::fuse_minimum_from_scheme, 77},
    From{"worm_select_modes", &Rules::worm_select_modes, 77},
    From{"placed_object_counts", &Rules::placed_object_counts, 58},
    From{"fourth_crate_kind_shares", &Rules::fourth_crate_kind_shares, 498},
    // Setup: the compatibility overrides.
    From{"alliance_rows_not_afresh", &Rules::alliance_rows_not_afresh, 14},
    From{"first_team_adds_ammunition", &Rules::first_team_adds_ammunition, 18},
    From{"many_mines_kept", &Rules::many_mines_kept, 58},
    From{"control_rules_10", &Rules::control_rules_10, 484},
    From{"hidden_crates_by_default", &Rules::hidden_crates_by_default, 80},
    From{"fire_cooling_whole", &Rules::fire_cooling_whole, 92},
    From{"rope_aim_limited_by_default", &Rules::rope_aim_limited_by_default, -2},
    From{"drops_kept_to_shot_limit_by_default", &Rules::drops_kept_to_shot_limit_by_default, -1},
    From{"terrain_overlap_solid_by_default", &Rules::terrain_overlap_solid_by_default, 484},
    From{"unset_emulation_bucket_newest", &Rules::unset_emulation_bucket_newest, 486},
    // Setup: the alliances' weapons.
    From{"utility_delays_read", &Rules::utility_delays_read, 92},
    From{"late_weapon_delays_read", &Rules::late_weapon_delays_read, 420},
    From{"negative_scheme_delays_lowered", &Rules::negative_scheme_delays_lowered, 406},
    From{"scales_delay_read", &Rules::scales_delay_read, 53},
    From{"team_weapon_to_opening_team", &Rules::team_weapon_to_opening_team, 21},
    From{"team_weapon_second_amount", &Rules::team_weapon_second_amount, -2},
    // Setup: the land's limits.
    From{"old_peer_water_uncapped", &Rules::old_peer_water_uncapped, 72},
    From{"quota_raises_spawn_limit", &Rules::quota_raises_spawn_limit, 72},
    From{"many_worms_raise_spawn_limit", &Rules::many_worms_raise_spawn_limit, 59},
    From{"placed_objects_raise_spawn_limit", &Rules::placed_objects_raise_spawn_limit, 58},
    // Setup: the participants' rules.
    From{"checksum_resync_flag", &Rules::checksum_resync_flag, 72},
    From{"checksum_glyphs_by_version", &Rules::checksum_glyphs_by_version, 33},
    From{"checksum_glyphs_current", &Rules::checksum_glyphs_current, 43},
    From{"worm_order_loose_for_all", &Rules::worm_order_loose_for_all, 90},
    From{"standings_weigh_health_for_all", &Rules::standings_weigh_health_for_all, 130},
    From{"standings_weigh_health_unvoted", &Rules::standings_weigh_health_unvoted, 129},
    From{"turn_step_notifies_for_none", &Rules::turn_step_notifies_for_none, 136},
    From{"sheep_withheld_for_all", &Rules::sheep_withheld_for_all, 182},
    From{"sheep_withheld_by_vote", &Rules::sheep_withheld_by_vote, 175},
    From{"scatter_mirrored_for_none", &Rules::scatter_mirrored_for_none, 84},
    From{"team_state_rule_for_none", &Rules::team_state_rule_for_none, 259},
    From{"team_state_rule_for_all", &Rules::team_state_rule_for_all, -1},
    From{"cluster_countdown_for_none", &Rules::cluster_countdown_for_none, 266},
    From{"cluster_countdown_for_all", &Rules::cluster_countdown_for_all, 52},
    From{"team_names_plain_for_all", &Rules::team_names_plain_for_all, 217},
    From{"team_names_plain_unvoted", &Rules::team_names_plain_unvoted, 210},
    From{"reaction_marks_short_for_none", &Rules::reaction_marks_short_for_none, 168},
    From{"pickups_after_damage_for_none", &Rules::pickups_after_damage_for_none, 329},
    From{"old_participant_unmarked", &Rules::old_participant_unmarked, 364},
    From{"snapshot_rule_for_none", &Rules::snapshot_rule_for_none, 132},
    From{"snapshot_rule_for_all", &Rules::snapshot_rule_for_all, -2},
    From{"snapshot_layout_newest", &Rules::snapshot_layout_newest, 132},
    // Setup: the settings' last flags.
    From{"nuclear_bomb_seal_unvoted", &Rules::nuclear_bomb_seal_unvoted, -2},
    From{"launch_flags_unvoted", &Rules::launch_flags_unvoted, 78},
    // Setup: the weapon table.
    From{"mine_strike_mines_narrowed", &Rules::mine_strike_mines_narrowed, 31},
    From{"missile_and_mortar_own_types", &Rules::missile_and_mortar_own_types, 33},
    From{"sheep_launcher_flight_changed", &Rules::sheep_launcher_flight_changed, 496},
    From{"weapon_cap_fixed", &Rules::weapon_cap_fixed, 50},
    From{"sheep_copied_late", &Rules::sheep_copied_late, -1},
    From{"divisor_repair_silent", &Rules::divisor_repair_silent, 52},
    From{"aqua_sheep_ammo_added", &Rules::aqua_sheep_ammo_added, 10},
    From{"negative_delays_kept", &Rules::negative_delays_kept, 406},
    From{"weapon_availability_states", &Rules::weapon_availability_states, 42},
    From{"endless_turns_withhold_double_time", &Rules::endless_turns_withhold_double_time, 210},
    From{"weapon_bag_only_available", &Rules::weapon_bag_only_available, 77},
    From{"level_girder_cut", &Rules::level_girder_cut, 44},
    // Setup: the match's data.
    From{"border_not_inset", &Rules::border_not_inset, -1},
    From{"projectile_limits_by_map", &Rules::projectile_limits_by_map, 51},
    From{"water_level_floored", &Rules::water_level_floored, 378},
    From{"frame_unknown_1_wide", &Rules::frame_unknown_1_wide, -1},
    // Effects.
    From{"shed_particles_jitter", &Rules::shed_particles_jitter, -2},
    // Match: commands and players.
    From{"round_end_tells_manager", &Rules::round_end_tells_manager, 77},
    From{"first_recordings_elect", &Rules::first_recordings_elect, 3},
    From{"reports_by_code", &Rules::reports_by_code, 17},
    // View: the worms, the teams and the landscape.
    From{"landscape_checksum_skips_art", &Rules::landscape_checksum_skips_art, 33},
    From{"teams_seen_by_colour", &Rules::teams_seen_by_colour, 131},
    From{"teleport_target_outlined", &Rules::teleport_target_outlined, -2},
    From{"laser_sight_during_turn", &Rules::laser_sight_during_turn, 484},
    From{"flying_rope_checks_wrap", &Rules::flying_rope_checks_wrap, 287},
    From{"eight_aim_steps", &Rules::eight_aim_steps, 56},
    From{"more_glyphs_lean", &Rules::more_glyphs_lean, 93},
    From{"tumble_spins_by_facing", &Rules::tumble_spins_by_facing, 8},
    From{"fuel_shown_without_turn", &Rules::fuel_shown_without_turn, 487},
    // Input: the team's commands.
    From{"wide_cursor", &Rules::wide_cursor, 31},
    From{"girder_click_untested", &Rules::girder_click_untested, -1},
    From{"teleport_click_anywhere", &Rules::teleport_click_anywhere, 2},
    From{"flying_click_launches_super_weapon", &Rules::flying_click_launches_super_weapon, 385},
    From{"panel_shows_every_alliance", &Rules::panel_shows_every_alliance, 51},
    From{"panel_hides_delayed", &Rules::panel_hides_delayed, 406},
    From{"tools_not_refused_by_bits", &Rules::tools_not_refused_by_bits, 29},
    From{"walking_shot_reads_keys", &Rules::walking_shot_reads_keys, 487},
    From{"position_lock_key", &Rules::position_lock_key, -1},
    From{"keys_while_cursor_aims", &Rules::keys_while_cursor_aims, 483},
    From{"lock_facing_key", &Rules::lock_facing_key, 29},
    From{"history_keys_online", &Rules::history_keys_online, 52},
    // State: the stream's layouts.
    From{"current_stream_layouts", &Rules::current_stream_layouts, FIRST_STREAM_VERSION},
    From{"big_handle_registry", &Rules::big_handle_registry, BIG_REGISTRY_VERSION},
    From{"whole_worm_block", &Rules::whole_worm_block, WHOLE_WORM_BLOCK_VERSION},
    From{"worm_block_all_but_one", &Rules::worm_block_all_but_one, 93},
    From{"worm_block_all_but_two", &Rules::worm_block_all_but_two, 52},
    From{"worm_block_all_but_three", &Rules::worm_block_all_but_three, 30},
    From{"whole_projectile_block", &Rules::whole_projectile_block, 30},
    From{"whole_mine_block", &Rules::whole_mine_block, 30},
    From{"whole_oil_drum_block", &Rules::whole_oil_drum_block, 41},
    From{"whole_fire_block", &Rules::whole_fire_block, 41},
    From{"whole_gas_cloud_block", &Rules::whole_gas_cloud_block, 52},
    From{"whole_random_and_frame_blocks", &Rules::whole_random_and_frame_blocks, OLD_LAYOUTS_VERSION},
    From{"whole_team_block", &Rules::whole_team_block, 77},
    From{"whole_crate_block", &Rules::whole_crate_block, 80},
    From{"crate_block_names_trigger_team", &Rules::crate_block_names_trigger_team, 41},
    From{"weapon_drop_flags_streamed", &Rules::weapon_drop_flags_streamed, WEAPON_DROP_FLAGS_VERSION},
    From{"frame_time_scale_streamed", &Rules::frame_time_scale_streamed, FRAME_TIME_SCALE_VERSION},
};

constexpr std::array WITHIN_RULES{
    Within{"turn_over_clears_poisoners", &Rules::turn_over_clears_poisoners, 78, 83},
    Within{"flung_jump_rethrows_rope", &Rules::flung_jump_rethrows_rope, 41, 85},
    Within{"walking_shot_double_time", &Rules::walking_shot_double_time, 210, 484},
    Within{"damping_by_wind", &Rules::damping_by_wind, 486, 496},
    Within{"poison_waits_for_sudden_death", &Rules::poison_waits_for_sudden_death, 168, 392},
    Within{"sudden_death_clears_worm_select", &Rules::sudden_death_clears_worm_select, -1, 2},
    Within{"worm_select_past_sudden_death", &Rules::worm_select_past_sudden_death, -1, 2},
    Within{"gas_rises_first", &Rules::gas_rises_first, 84, 132},
    Within{"team_bag_starts_full", &Rules::team_bag_starts_full, 77, 93},
    Within{"weapon_choice_ignores_rope", &Rules::weapon_choice_ignores_rope, 26, 29},
    Within{"retreat_holds_cursor", &Rules::retreat_holds_cursor, 483, 487},
    Within{"request_sets_worm_select", &Rules::request_sets_worm_select, -1, 2},
    Within{"headerless_recording_family_1", &Rules::headerless_recording_family_1, 72, 77},
    Within{"headerless_recording_family_2", &Rules::headerless_recording_family_2, 82, 83},
    Within{"family_3_second_bucket", &Rules::family_3_second_bucket, 82, 83},
    Within{"explosions_push_projectiles_by_default", &Rules::explosions_push_projectiles_by_default, 78, 79},
    Within{"drill_push_carries_speed_by_default", &Rules::drill_push_carries_speed_by_default, 93, 94},
    Within{"scatter_mirrored_unvoted", &Rules::scatter_mirrored_unvoted, 83, 84},
    Within{"hidden_drops_voted", &Rules::hidden_drops_voted, 301, 308},
    Within{"legacy_manager", &Rules::legacy_manager, -2, -1},
    Within{"panel_always_opens", &Rules::panel_always_opens, 51, 52},
};

}  // namespace

TEST_CASE("a rule holds from its logic version on", "[rules]") {
    for (const From& cutoff : FROM_RULES) {
        INFO(cutoff.name);
        CHECK_FALSE(holds(cutoff.rule, cutoff.first - 1));
        CHECK(holds(cutoff.rule, cutoff.first));
        CHECK(holds(cutoff.rule, cutoff.first + 1));
    }
}

TEST_CASE("a span's rule holds from its first version to the one before its end", "[rules]") {
    for (const Within& span : WITHIN_RULES) {
        INFO(span.name);
        CHECK_FALSE(holds(span.rule, span.first - 1));
        CHECK(holds(span.rule, span.first));

        // A span of one version ends the version after its first.
        if (span.first + 1 < span.end) {
            CHECK(holds(span.rule, span.first + 1));
        }

        CHECK(holds(span.rule, span.end - 1));
        CHECK_FALSE(holds(span.rule, span.end));
        CHECK_FALSE(holds(span.rule, span.end + 1));
    }
}

TEST_CASE("the WORMHEAD logic version adds its gate without changing the WA 3.8.1 rules", "[rules]") {
    constexpr std::int32_t WA_381 = 500;
    constexpr std::int32_t WORMHEAD = 0x10000;
    CHECK_FALSE(holds(&Rules::wormhead, WA_381));
    CHECK(holds(&Rules::wormhead, WORMHEAD));
    for (const From& cutoff : FROM_RULES) {
        if (cutoff.rule != &Rules::wormhead) {
            INFO(cutoff.name);
            CHECK(holds(cutoff.rule, WORMHEAD) == holds(cutoff.rule, WA_381));
        }
    }
    for (const Within& span : WITHIN_RULES) {
        INFO(span.name);
        CHECK(holds(span.rule, WORMHEAD) == holds(span.rule, WA_381));
    }
    CHECK(holds(&Rules::launch_ahead_of_worm, WORMHEAD) == holds(&Rules::launch_ahead_of_worm, WA_381));
}

TEST_CASE("a mortar or a homing missile leaves ahead of the worm at every logic version but 33", "[rules]") {
    CHECK(holds(&Rules::launch_ahead_of_worm, 32));
    CHECK_FALSE(holds(&Rules::launch_ahead_of_worm, 33));
    CHECK(holds(&Rules::launch_ahead_of_worm, 34));
}

TEST_CASE("a match's settings give the rules of its logic version", "[rules]") {
    Settings settings;
    settings.logic_version = 93;
    CHECK(settings.rules().logic_version() == 93);
    CHECK(settings.rules().team_worm_bags());
    settings.logic_version = 92;
    CHECK_FALSE(settings.rules().team_worm_bags());
}
