// SPDX-License-Identifier: GPL-3.0-or-later
// The rules a logic version plays by: one predicate for each logic-version
// cut-off in the game, named after what it changes. A predicate
// holds from its version on; a few hold for a span of versions, one at every
// version but one. Each comment gives the version and what the game does
// differently. WORMHEAD's own rules come last. tests/state/rules_tests.cc
// walks every cut-off. A match's rules come from Settings::rules().
#pragma once

#include <cstdint>

namespace wh::sim {

// The named logic versions: WORMHEAD's own, and the stream layouts' cut-offs
// the stream's tests and fuzzer step across.

// WORMHEAD's own rules: a logic version past every one WA.exe knows, so no
// WA match or recording has it. Only wormhead's own match setup sets it, once
// WA's setup has run at a WA logic version. WA's rules play as at their
// newest under it. A change to how a match by WORMHEAD's rules plays raises it:
// a recording holds the one it was played at
// (docs/formats/protocol/wormhead_replay.md).
inline constexpr std::int32_t WORMHEAD_LOGIC_VERSION = 0x10000;

// The oldest logic version whose stream layout wh-sim handles: from -1 the
// objects write their blocks whole or without their last dwords; before,
// in other layouts.
inline constexpr std::int32_t FIRST_STREAM_VERSION = -1;

// From this logic version the handle registry holds 1024 slots, 256
// before.
inline constexpr std::int32_t BIG_REGISTRY_VERSION = 60;

// From this logic version the random block and the manager's frame block are
// whole.
inline constexpr std::int32_t OLD_LAYOUTS_VERSION = 101;

// From this logic version a worm writes its whole 0x248-byte block.
inline constexpr std::int32_t WHOLE_WORM_BLOCK_VERSION = 392;

// From this logic version the team region is followed by the weapon-drop
// flags, unless the scheme hides them (the team region's writer,
// on the match's mirror of the version).
inline constexpr std::int32_t WEAPON_DROP_FLAGS_VERSION = 301;

// From this logic version the frame-time scale ends the hashed record.
inline constexpr std::int32_t FRAME_TIME_SCALE_VERSION = 497;

class Rules {
public:
    constexpr explicit Rules(std::int32_t logic_version) noexcept : version_{logic_version} {}

    [[nodiscard]] constexpr std::int32_t logic_version() const noexcept { return version_; }

    // Worms: animations.

    // 95: the idle pairs marked for it (bit 1 in the table) count too.
    [[nodiscard]] constexpr bool marked_idle_pairs() const noexcept { return from(95); }

    // 189: a throw's recoil starts its animation over.
    [[nodiscard]] constexpr bool throw_restarts_recoil() const noexcept { return from(189); }

    // Worms: keys and turns.

    // 84: a team whose flag 4 is set draws from the match's generator on each
    // of its worms' frames (message FRAME).
    [[nodiscard]] constexpr bool flagged_team_draws_each_frame() const noexcept { return from(84); }

    // 30: a worm that cannot walk still lets go of its jet pack or parachute
    // with the jump key.
    [[nodiscard]] constexpr bool jump_key_works_jet_pack_and_parachute() const noexcept { return from(30); }

    // -1: the jump's wind-up turns the worm to its walking keys.
    [[nodiscard]] constexpr bool jump_wind_up_turns_worm() const noexcept { return from(-1); }

    // 48: a walk starts again when its keys turn.
    [[nodiscard]] constexpr bool walk_restarts_on_turn() const noexcept { return from(48); }

    // 31: a walk that stops may leave the worm stuck.
    [[nodiscard]] constexpr bool walk_stop_can_stick() const noexcept { return from(31); }

    // 32:... only when it fell through the floor.
    [[nodiscard]] constexpr bool walk_stop_sticks_only_through_floor() const noexcept { return from(32); }

    // 152: the walking keys wait while a rope flies out.
    [[nodiscard]] constexpr bool walking_keys_wait_for_flying_rope() const noexcept { return from(152); }

    // 315: a swimming worm at rest stops the crate pickup scan.
    [[nodiscard]] constexpr bool resting_swimmer_stops_pickups() const noexcept { return from(315); }

    // -1: the turn's start sets the cursor's target.
    [[nodiscard]] constexpr bool turn_start_sets_target() const noexcept { return from(-1); }

    // 259:... by clearing its mark only; before, at the map's middle.
    [[nodiscard]] constexpr bool turn_start_keeps_target() const noexcept { return from(259); }

    // 487: a worm without health lets go at its turn's end under the
    // scheme's control rules, and its turn counts as used up.
    [[nodiscard]] constexpr bool dead_worm_lets_go() const noexcept { return from(487); }

    // 484: below dead_worm_lets_go, a worm without health in flight is
    // knocked.
    [[nodiscard]] constexpr bool dead_flying_worm_knocked() const noexcept { return from(484); }

    // 487: a worm at rest that lets go stands rather than falls.
    [[nodiscard]] constexpr bool released_resting_worm_stands() const noexcept { return from(487); }

    // 78 to 82: the turn's end clears who poisoned the worm.
    [[nodiscard]] constexpr bool turn_over_clears_poisoners() const noexcept { return within(78, 83); }

    // Worms: weapons.

    // 26: a weapon may be changed while the rope flies out.
    [[nodiscard]] constexpr bool flying_rope_allows_weapon_change() const noexcept { return from(26); }

    // 28:... unless it is the turn's first rope.
    [[nodiscard]] constexpr bool first_flying_rope_blocks_weapon_change() const noexcept { return from(28); }

    // -1: the target message's direction and handle are checked.
    [[nodiscard]] constexpr bool target_message_checked() const noexcept { return from(-1); }

    // 33: a burst under way may target handle 0.
    [[nodiscard]] constexpr bool burst_targets_handle_zero() const noexcept { return from(33); }

    // 29: the walking keys turn the worm as it fires.
    [[nodiscard]] constexpr bool fire_turns_worm() const noexcept { return from(29); }

    // 48: a refused shot leaves the worm's facing alone.
    [[nodiscard]] constexpr bool refused_shot_keeps_facing() const noexcept { return from(48); }

    // -1: a teleport's target moves to where the worm fits.
    [[nodiscard]] constexpr bool teleport_target_needs_clearance() const noexcept { return from(-1); }

    // -1: a girder's place must fit.
    [[nodiscard]] constexpr bool girder_target_must_fit() const noexcept { return from(-1); }

    // 33: a girder without a handle needs no place.
    [[nodiscard]] constexpr bool handleless_girder_needs_no_place() const noexcept { return from(33); }

    // 259: a shot without a target is refused with a beep.
    [[nodiscard]] constexpr bool targetless_shot_beeps() const noexcept { return from(259); }

    // 448: a worm waiting to be placed fires its teleport as a later
    // shot.
    [[nodiscard]] constexpr bool placing_worm_fires_again() const noexcept { return from(448); }

    // 487: the fire key does nothing while the turn's retreat runs.
    [[nodiscard]] constexpr bool retreat_ignores_fire_key() const noexcept { return from(487); }

    // 21: a repeating weapon marks the turn running.
    [[nodiscard]] constexpr bool repeat_marks_turn_running() const noexcept { return from(21); }

    // Every version but 33: a mortar or a homing missile leaves 14 times its
    // direction ahead of the worm.
    [[nodiscard]] constexpr bool launch_ahead_of_worm() const noexcept { return except(33); }

    // 56: the blow torch aims in a third of the aim, in whole
    // steps.
    [[nodiscard]] constexpr bool blow_torch_aims_in_steps() const noexcept { return from(56); }

    // 52: a placed burst stops at the turn's shot limit.
    [[nodiscard]] constexpr bool burst_stops_at_shot_limit() const noexcept { return from(52); }

    // 101: the Surrender and the Skip Go keep the weapon out.
    [[nodiscard]] constexpr bool surrender_and_skip_go_keep_weapon() const noexcept { return from(101); }

    // -1: a fuse or count message out of the scheme's range is ignored.
    [[nodiscard]] constexpr bool weapon_settings_checked() const noexcept { return from(-1); }

    // 175: the place of a teleport or girder in flight is asked
    // again.
    [[nodiscard]] constexpr bool place_asked_again() const noexcept { return from(175); }

    // 350:... but not a girder's without a handle.
    [[nodiscard]] constexpr bool handleless_girder_not_asked_again() const noexcept { return from(350); }

    // 42: a burst with nothing in hand leaves the match data's status
    // alone.
    [[nodiscard]] constexpr bool empty_burst_without_status() const noexcept { return from(42); }

    // 130:... and goes on without a shot.
    [[nodiscard]] constexpr bool empty_burst_goes_on() const noexcept { return from(130); }

    // 101: putting the weapon away clears its repeats.
    [[nodiscard]] constexpr bool weapon_away_clears_repeats() const noexcept { return from(101); }

    // 29: a utility whose bit is set already clears it.
    [[nodiscard]] constexpr bool utility_bit_toggles() const noexcept { return from(29); }

    // Worms: ropes, bungees and hanging.

    // 484: a stuck worm's rope flies on.
    [[nodiscard]] constexpr bool stuck_worm_keeps_rope() const noexcept { return from(484); }

    // 151: an idle worm's rope flies on.
    [[nodiscard]] constexpr bool idle_worm_keeps_rope() const noexcept { return from(151); }

    // 77: a worm thrown about tumbles in state TUMBLING_NEW, not TUMBLING,
    // and a rope flies on through that tumble rather than a slow fall.
    [[nodiscard]] constexpr bool new_tumble_state() const noexcept { return from(77); }

    // 107: the rope flies from the worm's exact position, not its whole
    // pixel.
    [[nodiscard]] constexpr bool rope_from_exact_position() const noexcept { return from(107); }

    // 35: a caught rope holds from 10 pixels on, without fitting the worm
    // round its place.
    [[nodiscard]] constexpr bool rope_holds_without_fitting() const noexcept { return from(35); }

    // 49: under super weapons a rope may be thrown again in the
    // air.
    [[nodiscard]] constexpr bool super_rope_rethrows() const noexcept { return from(49); }

    // 2: the fire key while hanging checks the weapon in hand.
    [[nodiscard]] constexpr bool hanging_fire_checks_weapon() const noexcept { return from(2); }

    // 462: nothing in hand beeps at the worm.
    [[nodiscard]] constexpr bool empty_hand_beeps() const noexcept { return from(462); }

    // 43: nothing in hand while hanging leaves the match data's status
    // alone.
    [[nodiscard]] constexpr bool empty_hand_without_status() const noexcept { return from(43); }

    // 378: a shot while hanging needs a target.
    [[nodiscard]] constexpr bool hanging_shot_needs_target() const noexcept { return from(378); }

    // 385:... only a weapon that aims at one does.
    [[nodiscard]] constexpr bool only_targeted_weapons_need_target() const noexcept { return from(385); }

    // 49: a rope still flying out refuses the jump while flung.
    [[nodiscard]] constexpr bool flying_rope_refuses_flung_jump() const noexcept { return from(49); }

    // 385: the jump while flung fires the weapon in hand.
    [[nodiscard]] constexpr bool flung_jump_fires_weapon() const noexcept { return from(385); }

    // 41 to 84: the jump while flung lets a rope be thrown again.
    [[nodiscard]] constexpr bool flung_jump_rethrows_rope() const noexcept { return within(41, 85); }

    // 44: landing from a tumble gives the turn's rope back.
    [[nodiscard]] constexpr bool landing_gives_rope_back() const noexcept { return from(44); }

    // 494:... unless the rope still flies.
    [[nodiscard]] constexpr bool flying_rope_survives_landing() const noexcept { return from(494); }

    // 71: the bungee's rest length is 7/8 of the drop in 16.16.
    [[nodiscard]] constexpr bool bungee_rest_in_fixed_point() const noexcept { return from(71); }

    // 114: the bungee's drop passes through everything but the
    // landscape.
    [[nodiscard]] constexpr bool bungee_drops_through_objects() const noexcept { return from(114); }

    // 168: taking the bungee holds the physics for 12 frames.
    [[nodiscard]] constexpr bool bungee_holds_physics() const noexcept { return from(168); }

    // Worms: in the match.

    // 93: a team keeps a bag of its worms, which a worm joins as it is made
    // and leaves as it goes.
    [[nodiscard]] constexpr bool team_worm_bags() const noexcept { return from(93); }

    // 59: with emulation bucket 35 or later, all 50 tracked pairs are looked
    // at, not the first 20.
    [[nodiscard]] constexpr bool all_tracked_pairs() const noexcept { return from(59); }

    // 153: an arc's distance sum that overflows does not count as
    // near.
    [[nodiscard]] constexpr bool overflowing_distance_misses() const noexcept { return from(153); }

    // 94: the surrender crate holds only weapons another alliance
    // has.
    [[nodiscard]] constexpr bool surrender_crate_only_shared_weapons() const noexcept { return from(94); }

    // 55:... and counts only those with ammunition left.
    [[nodiscard]] constexpr bool surrender_crate_counts_ammo() const noexcept { return from(55); }

    // 499: a swimming worm hit keeps its sideways speed.
    [[nodiscard]] constexpr bool swimmer_keeps_sideways_speed() const noexcept { return from(499); }

    // 217: an explosion leaves a teleporting worm's state alone.
    [[nodiscard]] constexpr bool explosion_spares_teleport() const noexcept { return from(217); }

    // 144: the axe's share (message PUSH's kind 10) leaves the fall damage
    // alone.
    [[nodiscard]] constexpr bool axe_keeps_fall_damage() const noexcept { return from(144); }

    // 217: the teleport and the blow torch hold the worm's settling until
    // they end, not for a frame.
    [[nodiscard]] constexpr bool settle_hold_until_released() const noexcept { return from(217); }

    // 224: a drowned worm's damage figure rises from the map's
    // bottom.
    [[nodiscard]] constexpr bool drowned_figure_from_map_bottom() const noexcept { return from(224); }

    // Worms: physics.

    // 53: a worm at rest taking the drill is given the least speed
    // down.
    [[nodiscard]] constexpr bool drill_starts_falling() const noexcept { return from(53); }

    // 93: a drill landing ten frames after its last hit may hit
    // again.
    [[nodiscard]] constexpr bool drill_hits_again() const noexcept { return from(93); }

    // 175:... but not on the landscape.
    [[nodiscard]] constexpr bool drill_hits_again_off_landscape() const noexcept { return from(175); }

    // 20: a worm whose fall damage is 0 takes none.
    [[nodiscard]] constexpr bool fall_damage_can_be_off() const noexcept { return from(20); }

    // 29: a fall's excess speed is measured past the gravity.
    [[nodiscard]] constexpr bool fall_excess_by_gravity() const noexcept { return from(29); }

    // 9: below fall_excess_by_gravity, past 8 pixels a frame, not
    // 7.
    [[nodiscard]] constexpr bool fall_excess_from_8_pixels() const noexcept { return from(9); }

    // 224: the fall damage divides by 18 through its reciprocal.
    [[nodiscard]] constexpr bool fall_damage_by_reciprocal() const noexcept { return from(224); }

    // 19: below fall_damage_by_reciprocal, the fall damage is one
    // more.
    [[nodiscard]] constexpr bool fall_damage_adds_one() const noexcept { return from(19); }

    // 31: a hard landing is measured past the gravity.
    [[nodiscard]] constexpr bool hard_landing_by_gravity() const noexcept { return from(31); }

    // 93: running into a worm it knocked moving is no landing.
    [[nodiscard]] constexpr bool knocked_worm_is_no_landing() const noexcept { return from(93); }

    // 488: the thud as the worm's arc hits something is silent.
    [[nodiscard]] constexpr bool arc_thud_silent() const noexcept { return from(488); }

    // 489:... unless the worm has the turn.
    [[nodiscard]] constexpr bool arc_thud_on_turn() const noexcept { return from(489); }

    // -2: a sliding worm with the turn pushes by the scheme's percent.
    [[nodiscard]] constexpr bool push_by_percent() const noexcept { return from(-2); }

    // -1: a pushed worm with the turn takes its own state, not its pusher's.
    [[nodiscard]] constexpr bool pushed_turn_worm_keeps_moving() const noexcept { return from(-1); }

    // 21:... and slides rather than falls.
    [[nodiscard]] constexpr bool pushed_turn_worm_slides() const noexcept { return from(21); }

    // 45: a key's thrust takes effect again at any speed, not below 16 pixels
    // a frame only.
    [[nodiscard]] constexpr bool thrust_at_any_speed() const noexcept { return from(45); }

    // 484: skimming off the water leaves a swimming worm swimming.
    [[nodiscard]] constexpr bool skim_spares_swimmers() const noexcept { return from(484); }

    // 78: leaving the jet pack, the worm measures the slope once it
    // stops.
    [[nodiscard]] constexpr bool jet_pack_exit_probes_ground() const noexcept { return from(78); }

    // 152: a swimming worm about to drown stays frozen.
    [[nodiscard]] constexpr bool drowning_swimmer_stays_frozen() const noexcept { return from(152); }

    // 130: with early emulation, the idle-position rule leaves a still worm
    // at its idle place where it is.
    [[nodiscard]] constexpr bool idle_capture_spares_still_worm() const noexcept { return from(130); }

    // 77: a drowning worm is counted once.
    [[nodiscard]] constexpr bool drowning_counted_once() const noexcept { return from(77); }

    // 95: the fire punch's recoil measures the ground.
    [[nodiscard]] constexpr bool fire_punch_probes_ground() const noexcept { return from(95); }

    // 60: the kamikaze flies from the worm's exact position and leaves the
    // map past its edge.
    [[nodiscard]] constexpr bool kamikaze_exact_position() const noexcept { return from(60); }

    // 441: the kamikaze stops where its cut meets the landscape.
    [[nodiscard]] constexpr bool kamikaze_stops_at_landscape() const noexcept { return from(441); }

    // Worms: crates.

    // 484: an instant utility acts at once while the team's worm waits to be
    // placed.
    [[nodiscard]] constexpr bool instant_utilities_while_placing() const noexcept { return from(484); }

    // 31: a health crate heals a worm only while its health covers the damage
    // waiting.
    [[nodiscard]] constexpr bool health_crate_waits_for_damage() const noexcept { return from(31); }

    // 94: an endless supply's line names the weapon alone.
    [[nodiscard]] constexpr bool endless_pickup_named_alone() const noexcept { return from(94); }

    // 35: a team speaking Russian queues its pickup's sounds.
    [[nodiscard]] constexpr bool russian_pickup_queued() const noexcept { return from(35); }

    // 434: a worm takes every crate in reach, not the first.
    [[nodiscard]] constexpr bool collects_every_crate_in_reach() const noexcept { return from(434); }

    // Worms: placing and teleporting.

    // -1: below clearance_search, nothing at pixel 896 or lower fits.
    [[nodiscard]] constexpr bool clearance_stops_at_896() const noexcept { return from(-1); }

    // 2: the clearance is searched around the point.
    [[nodiscard]] constexpr bool clearance_search() const noexcept { return from(2); }

    // 31: the clearance tries the point itself only.
    [[nodiscard]] constexpr bool clearance_tries_only_point() const noexcept { return from(31); }

    // 26: a bordered map's top rows are passed over, not the search's
    // end.
    [[nodiscard]] constexpr bool clearance_passes_border_rows() const noexcept { return from(26); }

    // 26: on a map whose top blocks worms, the clearance keeps 8 pixels off
    // its sides.
    [[nodiscard]] constexpr bool clearance_keeps_off_sides() const noexcept { return from(26); }

    // 31:... and above the water.
    [[nodiscard]] constexpr bool clearance_keeps_above_water() const noexcept { return from(31); }

    // 53:... only while searching.
    [[nodiscard]] constexpr bool roof_margins_only_when_searching() const noexcept { return from(53); }

    // 364: the worm fits by its fit query, not by moving there and
    // back.
    [[nodiscard]] constexpr bool clearance_by_query() const noexcept { return from(364); }

    // 455: a teleported worm stands blocked.
    [[nodiscard]] constexpr bool teleported_worm_blocked() const noexcept { return from(455); }

    // 95: a teleported worm measures the ground where it arrived.
    [[nodiscard]] constexpr bool teleport_probes_ground() const noexcept { return from(95); }

    // Worms: poison.

    // 392: the poison is taken from the health once.
    [[nodiscard]] constexpr bool poison_taken_once() const noexcept { return from(392); }

    // 83: each poisoner has its own bit.
    [[nodiscard]] constexpr bool poison_by_poisoner() const noexcept { return from(83); }

    // 95: a cure plays the worm's cured animation.
    [[nodiscard]] constexpr bool cure_plays_animation() const noexcept { return from(95); }

    // 134:... only while the worm is idle.
    [[nodiscard]] constexpr bool cure_animation_only_when_idle() const noexcept { return from(134); }

    // Weapons: launching.

    // 60: a shot refused for the weapons' load shows no message.
    [[nodiscard]] constexpr bool overload_shows_no_message() const noexcept { return from(60); }

    // 107: a gun's pellet looks for the landscape from its exact position, not
    // its pixel.
    [[nodiscard]] constexpr bool pellet_from_exact_position() const noexcept { return from(107); }

    // 33: a girder without a handle pops like a crate.
    [[nodiscard]] constexpr bool handleless_girder_pops() const noexcept { return from(33); }

    // 80: the Armageddon looks at the map's middle only from a worm still
    // firing.
    [[nodiscard]] constexpr bool armageddon_camera_only_while_firing() const noexcept { return from(80); }

    // Weapons: arrows.

    // -1: an arrow collides with all but the gravestones, and flies past them.
    [[nodiscard]] constexpr bool arrow_passes_gravestones() const noexcept { return from(-1); }

    // 20:... and where it starts.
    [[nodiscard]] constexpr bool starting_arrow_passes_gravestones() const noexcept { return from(20); }

    // 7:... and where it sticks.
    [[nodiscard]] constexpr bool sticking_arrow_passes_gravestones() const noexcept { return from(7); }

    // 71: an arrow not moving across falls from 2048 pixels above the
    // map.
    [[nodiscard]] constexpr bool arrow_falls_from_above() const noexcept { return from(71); }

    // Weapons: projectiles.

    // 95: a burrowing shot's drop is a triple product.
    [[nodiscard]] constexpr bool dig_drop_exact() const noexcept { return from(95); }

    // 399:... and so is its drop as it comes out.
    [[nodiscard]] constexpr bool surfacing_drop_exact() const noexcept { return from(399); }

    // 210: a shot starts with no Double Times taken.
    [[nodiscard]] constexpr bool shot_counts_double_times() const noexcept { return from(210); }

    // 35: a fuse's call-out may be any of the fuse lines.
    [[nodiscard]] constexpr bool fuse_calls_every_line() const noexcept { return from(35); }

    // 44:... the last one only for sprites 50 and 56.
    [[nodiscard]] constexpr bool last_fuse_line_for_two_sprites() const noexcept { return from(44); }

    // 29: the steer keys steer a walking shot at its next frame, at most a
    // step either way.
    [[nodiscard]] constexpr bool steer_at_next_frame() const noexcept { return from(29); }

    // 78: an explosion that pushes a shot no longer only reports to
    // it.
    [[nodiscard]] constexpr bool explosion_pushes_shots() const noexcept { return from(78); }

    // 496: the Sheep Launcher's sheep no longer marks itself set off
    // early.
    [[nodiscard]] constexpr bool launched_sheep_not_marked_early() const noexcept { return from(496); }

    // 60: a flying shot's move stops at the coordinates' ends.
    [[nodiscard]] constexpr bool flying_shot_move_clamped() const noexcept { return from(60); }

    // 210 to 483: a walking shot's Double Time adds a share of its
    // fuse.
    [[nodiscard]] constexpr bool walking_shot_double_time() const noexcept { return within(210, 484); }

    // 434: a walking shot collects every crate in reach.
    [[nodiscard]] constexpr bool walking_shot_collects_every_crate() const noexcept { return from(434); }

    // Manager: weapons and retreats.

    // 31: a used weapon's retreat is at least the scheme's.
    [[nodiscard]] constexpr bool scheme_retreat_floor() const noexcept { return from(31); }

    // 371: a knocked worm keeps control under the super weapons.
    [[nodiscard]] constexpr bool knocked_super_worm_keeps_control() const noexcept { return from(371); }

    // 371: a weapon with repeats to come, or a placed burst, leaves the
    // retreat alone.
    [[nodiscard]] constexpr bool repeating_weapons_keep_retreat() const noexcept { return from(371); }

    // 484: more turn time from a utility is reported to the
    // manager.
    [[nodiscard]] constexpr bool turn_time_extension_reported() const noexcept { return from(484); }

    // Manager: messages.

    // -1: message OLD_RULE_ON no longer turns an old rule on.
    [[nodiscard]] constexpr bool old_rule_message_ignored() const noexcept { return from(-1); }

    // -1: the projectiles' listener no longer passes message OLD_RULE_ON.
    [[nodiscard]] constexpr bool projectile_listener_skips_old_rule_on() const noexcept { return from(-1); }

    // 78: an explosion's hit no longer counts toward the turn's
    // reaction.
    [[nodiscard]] constexpr bool explosion_hit_ignored() const noexcept { return from(78); }

    // 487: a weapon cannot be selected while the retreat runs.
    [[nodiscard]] constexpr bool retreat_blocks_weapon_select() const noexcept { return from(487); }

    // 484: the next worm cannot be chosen while worms are being
    // placed.
    [[nodiscard]] constexpr bool placing_blocks_next_worm() const noexcept { return from(484); }

    // 168: shown damage cuts the wait for the physics and for losing
    // control.
    [[nodiscard]] constexpr bool shown_damage_cuts_waits() const noexcept { return from(168); }

    // Manager: crates.

    // 484: the Crate Shower no longer keeps the physics running.
    [[nodiscard]] constexpr bool shower_lets_physics_settle() const noexcept { return from(484); }

    // 406: a crate's lists leave out what the team may not take.
    [[nodiscard]] constexpr bool crate_lists_by_team() const noexcept { return from(406); }

    // 490: a raised sheep weighs four times its weight in the rich
    // list.
    [[nodiscard]] constexpr bool rich_sheep_four_times() const noexcept { return from(490); }

    // Manager: the frame.

    // 224: the health bars' full width counts this turn's damage
    // too.
    [[nodiscard]] constexpr bool bars_count_pending_damage() const noexcept { return from(224); }

    // 287: the lowest a worm may be stops short of the coordinates'
    // end.
    [[nodiscard]] constexpr bool spawn_floor_capped() const noexcept { return from(287); }

    // 101: a rain's shots belong to its team.
    [[nodiscard]] constexpr bool rain_shots_have_team() const noexcept { return from(101); }

    // Manager: the match's start.

    // 22: an alliance's first turn goes to the opening-th of its teams in
    // roster order, not to the opening team plus one.
    [[nodiscard]] constexpr bool cursors_by_roster() const noexcept { return from(22); }

    // 486: the world settles by the gravity, not by one
    // threshold.
    [[nodiscard]] constexpr bool settling_by_gravity() const noexcept { return from(486); }

    // 486 to 495:... and damps by the wind.
    [[nodiscard]] constexpr bool damping_by_wind() const noexcept { return within(486, 496); }

    // Manager: the turn's update.

    // 2: a worm still to be placed at its turn's end goes where a respawned
    // worm would, aimed.
    [[nodiscard]] constexpr bool timeout_places_by_respawn() const noexcept { return from(2); }

    // 487: a dead worm's turn ends when the time runs out.
    [[nodiscard]] constexpr bool timeout_ends_dead_worms_turn() const noexcept { return from(487); }

    // 485: the time running out is told to the team and its
    // worm.
    [[nodiscard]] constexpr bool timeout_told() const noexcept { return from(485); }

    // 484: utilities wait while worms are being placed.
    [[nodiscard]] constexpr bool placing_holds_utilities() const noexcept { return from(484); }

    // 484: by the weapon-rules version, a delayed utility takes effect while
    // a worm waits to be placed.
    [[nodiscard]] constexpr bool placing_uses_delayed_utilities() const noexcept { return from(484); }

    // 494: a Double Time gives up to the scheme's limit, not one
    // doubling.
    [[nodiscard]] constexpr bool double_time_up_to_limit() const noexcept { return from(494); }

    // 210: a Double Time lengthens the retreat too.
    [[nodiscard]] constexpr bool double_time_lengthens_retreat() const noexcept { return from(210); }

    // 43: a Double Time spares a turn already past 32768 seconds.
    [[nodiscard]] constexpr bool double_time_spares_long_turns() const noexcept { return from(43); }

    // 29: a team without its low gravity has the full gravity
    // back.
    [[nodiscard]] constexpr bool gravity_restored() const noexcept { return from(29); }

    // 92: the turn's end steps its phase on.
    [[nodiscard]] constexpr bool turn_end_steps_phase() const noexcept { return from(92); }

    // 168 to 391: the poison waits while sudden death's turns
    // run.
    [[nodiscard]] constexpr bool poison_waits_for_sudden_death() const noexcept { return within(168, 392); }

    // 121: the water rises at a turn's end only by a scheme's
    // amount.
    [[nodiscard]] constexpr bool water_rise_needs_amount() const noexcept { return from(121); }

    // 168: sudden death's nuclear poison is poisoner bit 4, not
    // 2.
    [[nodiscard]] constexpr bool nuclear_poison_bit_4() const noexcept { return from(168); }

    // -1 to 1: sudden death clears the scheme's worm select itself.
    [[nodiscard]] constexpr bool sudden_death_clears_worm_select() const noexcept { return within(-1, 2); }

    // 231: a worm that keeps control keeps its turn while damage
    // shows.
    [[nodiscard]] constexpr bool controlled_worm_keeps_turn() const noexcept { return from(231); }

    // Manager: teams.

    // 44: the Scales of Justice share among the living alliances.
    [[nodiscard]] constexpr bool scales_share_by_living_alliances() const noexcept { return from(44); }

    // 57:... and walk every alliance of the scheme.
    [[nodiscard]] constexpr bool scales_walk_scheme_alliances() const noexcept { return from(57); }

    // 54: standings with no health keep the bar's own width.
    [[nodiscard]] constexpr bool healthless_standings_kept() const noexcept { return from(54); }

    // 52: under win condition 1 a lone alliance plays until it
    // falls.
    [[nodiscard]] constexpr bool lone_alliance_plays_on() const noexcept { return from(52); }

    // 107: reaction set 3 clears the line queue for a surrender
    // too.
    [[nodiscard]] constexpr bool reaction_set_3_clears_queue() const noexcept { return from(107); }

    // -1 to 1: the scheme's worm select holds after sudden death.
    [[nodiscard]] constexpr bool worm_select_past_sudden_death() const noexcept { return within(-1, 2); }

    // -1: worm select needs two worms standing.
    [[nodiscard]] constexpr bool worm_select_needs_two_worms() const noexcept { return from(-1); }

    // 35: a reaction template's conditional codes take their
    // bytes.
    [[nodiscard]] constexpr bool conditional_reaction_marks() const noexcept { return from(35); }

    // Objects: crates and drop points.

    // 490: a crate lets a Sheep Launcher loose as a sheep, and the scheme's
    // option bit 2 raises its weight.
    [[nodiscard]] constexpr bool sheep_launcher_is_sheep() const noexcept { return from(490); }

    // -1: a crate's drop point is sampled as a worm's is.
    [[nodiscard]] constexpr bool crate_drop_points_sampled() const noexcept { return from(-1); }

    // 38: the floating worms rule out their places too.
    [[nodiscard]] constexpr bool drop_points_see_floating_worms() const noexcept { return from(38); }

    // 56: the drop point's passes step rows by the pictures'
    // strides.
    [[nodiscard]] constexpr bool drop_points_by_strides() const noexcept { return from(56); }

    // 44: worms of layers 5 and 6 rule out the air around them too, thinning
    // to its ends as a diamond.
    [[nodiscard]] constexpr bool drop_points_clear_diamonds() const noexcept { return from(44); }

    // 42: a worm put above a map without a border waits seven pixels above
    // it.
    [[nodiscard]] constexpr bool fallback_waits_above_map() const noexcept { return from(42); }

    // 43: a bordered map's worm goes a pixel above the lowest place, with no
    // error.
    [[nodiscard]] constexpr bool respawn_above_lowest() const noexcept { return from(43); }

    // 434: a strike's worm collects every crate in reach.
    [[nodiscard]] constexpr bool strike_worm_collects_every_crate() const noexcept { return from(434); }

    // Objects: fires.

    // 52: a fire with no lifetime is lit, not an error.
    [[nodiscard]] constexpr bool timeless_fire_lit() const noexcept { return from(52); }

    // 60: the oldest fire, when it is the one spreading, is cooled to
    // nothing.
    [[nodiscard]] constexpr bool spreading_fire_cooled() const noexcept { return from(60); }

    // 487: a fire's steps are as fine as its speed needs.
    [[nodiscard]] constexpr bool fire_fine_steps() const noexcept { return from(487); }

    // 392: a fire's places saturate at the coordinates' ends.
    [[nodiscard]] constexpr bool fire_places_saturate() const noexcept { return from(392); }

    // 427: an explosion heats a fire by a saturated distance.
    [[nodiscard]] constexpr bool fire_heat_saturates() const noexcept { return from(427); }

    // 308: when enemies' explosions pass through and allies' do not, only an
    // explosion of its own alliance reaches a fire.
    [[nodiscard]] constexpr bool fire_heated_by_own_alliance() const noexcept { return from(308); }

    // 84 to 131: a gas cloud rises before it falls.
    [[nodiscard]] constexpr bool gas_rises_first() const noexcept { return within(84, 132); }

    // Objects: mines and drums.

    // 61: an arming mine rubs like a placed one.
    [[nodiscard]] constexpr bool arming_mine_rubs() const noexcept { return from(61); }

    // 29: a mine checks for entities as its phase passes 1.0, not every so
    // many frames.
    [[nodiscard]] constexpr bool mine_checks_by_phase() const noexcept { return from(29); }

    // 486: a mine takes the team of what set it off when either side passes
    // through, not just one.
    [[nodiscard]] constexpr bool mine_takes_team_on_any_phasing() const noexcept { return from(486); }

    // 31: a dud can no longer be set off.
    [[nodiscard]] constexpr bool dud_mine_untriggered() const noexcept { return from(31); }

    // 486: a match of full phasing remembers who set a drum off.
    [[nodiscard]] constexpr bool drum_keeps_setter() const noexcept { return from(486); }

    // Teams: the roster and the turn.

    // 10: the roster's names are copied with strncpy, not strcpy.
    [[nodiscard]] constexpr bool names_by_strncpy() const noexcept { return from(10); }

    // 406: a weapon without ammunition keeps its delay.
    [[nodiscard]] constexpr bool empty_weapons_keep_delays() const noexcept { return from(406); }

    // 77 to 92: a team's bag starts with all eight worm slots.
    [[nodiscard]] constexpr bool team_bag_starts_full() const noexcept { return within(77, 93); }

    // -2: a computer team chooses its own weapon.
    [[nodiscard]] constexpr bool computer_team_chooses_weapon() const noexcept { return from(-2); }

    // 487: a worm switched to mid-turn picks its weapon afresh.
    [[nodiscard]] constexpr bool switched_worm_reselects() const noexcept { return from(487); }

    // 301: weapon delays count the alliance's turns, not the team's.
    [[nodiscard]] constexpr bool delays_count_alliance_turns() const noexcept { return from(301); }

    // 413: a freed weapon is announced only with ammunition.
    [[nodiscard]] constexpr bool freed_weapons_need_ammo() const noexcept { return from(413); }

    // 35: the freed weapons' collect line is queued, not said at
    // once.
    [[nodiscard]] constexpr bool freed_weapons_line_queued() const noexcept { return from(35); }

    // 24: a turn's end while a worm awaits placement holds the physics 12
    // frames.
    [[nodiscard]] constexpr bool placement_turn_end_short() const noexcept { return from(24); }

    // 455:... and a blocked worm in play holds it 36.
    [[nodiscard]] constexpr bool blocked_worm_holds_physics() const noexcept { return from(455); }

    // 357: a weapon done with leaves the target handle at 1 when it was
    // 0.
    [[nodiscard]] constexpr bool done_weapon_sets_target_handle() const noexcept { return from(357); }

    // 131: a team is seen by its own slot, not by its player's (team_seen).
    [[nodiscard]] constexpr bool team_seen_by_own_slot() const noexcept { return from(131); }

    // Teams: weapons and the cursor.

    // -1: a weapon is chosen only while the choice is open, and the Teleport
    // alone by a worm awaiting placement.
    [[nodiscard]] constexpr bool weapon_choice_checked() const noexcept { return from(-1); }

    // 484: Damage x2, the Crate Spy, Double Time and the Crate Shower are not
    // chosen.
    [[nodiscard]] constexpr bool utilities_not_chosen() const noexcept { return from(484); }

    // 484: by the weapon-rules version, a delay holds back every weapon but
    // the Teleport while a worm waits to be placed (the weapon's weight,
    // as the team's automatic commands reads it).
    [[nodiscard]] constexpr bool delays_hold_while_placing() const noexcept { return from(484); }

    // -2: by the weapon-rules version, the Select Worm needs a second living
    // worm.
    [[nodiscard]] constexpr bool select_worm_needs_two() const noexcept { return from(-2); }

    // 26 to 28: a weapon is chosen without asking the worm about its
    // rope.
    [[nodiscard]] constexpr bool weapon_choice_ignores_rope() const noexcept { return within(26, 29); }

    // 29: a worm whose rope was used is not busy for the choice.
    [[nodiscard]] constexpr bool used_rope_frees_choice() const noexcept { return from(29); }

    // 483 to 486: a weapon chosen while the retreat runs takes no
    // cursor.
    [[nodiscard]] constexpr bool retreat_holds_cursor() const noexcept { return within(483, 487); }

    // -1: a target is checked where it is placed.
    [[nodiscard]] constexpr bool targets_checked() const noexcept { return from(-1); }

    // 385: a knocked worm keeps the cursor under the super weapons.
    [[nodiscard]] constexpr bool knocked_super_worm_keeps_cursor() const noexcept { return from(385); }

    // 469: a target not placed keeps the cursor up and beeps.
    [[nodiscard]] constexpr bool unplaced_target_beeps() const noexcept { return from(469); }

    // 42: a map without a border no longer keeps the girder's picture 16
    // below its top.
    [[nodiscard]] constexpr bool unbordered_cursor_to_top() const noexcept { return from(42); }

    // 252: the girder's picture stays above the water.
    [[nodiscard]] constexpr bool girder_above_water() const noexcept { return from(252); }

    // 31: the girder's reach is from the picture's middle, not its
    // corner.
    [[nodiscard]] constexpr bool girder_reach_from_middle() const noexcept { return from(31); }

    // Teams: messages.

    // -1: message SET_CURSOR_WAY turns the cursor only one way or the other.
    [[nodiscard]] constexpr bool cursor_way_checked() const noexcept { return from(-1); }

    // -1: the position lock's messages go to the turn's worm.
    [[nodiscard]] constexpr bool position_lock_to_worm() const noexcept { return from(-1); }

    // 245: a surrendering team's worm leaves the water first.
    [[nodiscard]] constexpr bool surrender_leaves_water() const noexcept { return from(245); }

    // 487: a worm done with its turn cannot be passed on.
    [[nodiscard]] constexpr bool done_worm_blocks_next_worm() const noexcept { return from(487); }

    // 491: no next worm is no error.
    [[nodiscard]] constexpr bool no_next_worm_no_error() const noexcept { return from(491); }

    // 487: the time running out takes the ammunition owed.
    [[nodiscard]] constexpr bool timeout_takes_owed_ammo() const noexcept { return from(487); }

    // World: moving and colliding.

    // 24: a place is tested free by the collision test, not by moving there
    // and back.
    [[nodiscard]] constexpr bool probe_by_collision() const noexcept { return from(24); }

    // 196: a step along the ground stops at the coordinates' ends.
    [[nodiscard]] constexpr bool slide_saturates() const noexcept { return from(196); }

    // 60: a move along the speed stops at the coordinates' ends.
    [[nodiscard]] constexpr bool move_saturates() const noexcept { return from(60); }

    // 8: a drowned barrel or mine sinks through everything.
    [[nodiscard]] constexpr bool drowned_entities_sink() const noexcept { return from(8); }

    // 35:... and a drowned layer-12 entity.
    [[nodiscard]] constexpr bool drowned_layer_12_sinks() const noexcept { return from(35); }

    // 224: a floating entity that reaches the lowest spawn row drowns
    // there.
    [[nodiscard]] constexpr bool floater_drowns_at_floor() const noexcept { return from(224); }

    // 441: the physics pass moves an entity that changes layer only once (the
    // world's physics pass).
    [[nodiscard]] constexpr bool physics_moves_each_once() const noexcept { return from(441); }

    // 434: an entity slipping past a wall asks what blocks it to take the
    // hit.
    [[nodiscard]] constexpr bool wall_slip_asks_blockers() const noexcept { return from(434); }

    // World: the landscape and explosions.

    // 6: an explosion past the stencils cuts its own disc, up to 200 pixels
    // (in the landscape's art too).
    [[nodiscard]] constexpr bool crater_own_disc() const noexcept { return from(6); }

    // 78: a crate, mine or drum no longer clears the explosion's reports for
    // the objects after it.
    [[nodiscard]] constexpr bool explosion_reports_kept() const noexcept { return from(78); }

    // 484: entities of world list 13 do not block a girder.
    [[nodiscard]] constexpr bool girder_ignores_list_13() const noexcept { return from(484); }

    // World: lines.

    // 107: a line loses its hold when its anchor or a wrap's landscape
    // goes.
    [[nodiscard]] constexpr bool line_loses_hold() const noexcept { return from(107); }

    // 114:... a worm on the Bungee is not asked about its anchor, nor the
    // first wrap.
    [[nodiscard]] constexpr bool bungee_line_skips_anchor() const noexcept { return from(114); }

    // 31: a line unwraps only where the entity fits.
    [[nodiscard]] constexpr bool unwrap_needs_room() const noexcept { return from(31); }

    // 107: a wrap's flag is its turn from the last wrap.
    [[nodiscard]] constexpr bool wrap_flag_by_heading() const noexcept { return from(107); }

    // 168:... or the swing's direction when that is no turn.
    [[nodiscard]] constexpr bool level_wrap_flag_by_direction() const noexcept { return from(168); }

    // 336:... the direction shifted up a word rather than down.
    [[nodiscard]] constexpr bool wrap_direction_shifted_up() const noexcept { return from(336); }

    // 41: a line attached to a resting entity wakes it.
    [[nodiscard]] constexpr bool line_wakes_resting() const noexcept { return from(41); }

    // Setup: the request and the teams.

    // 10: the team names are read as the request's selectors parse them, not
    // raw.
    [[nodiscard]] constexpr bool team_names_parsed() const noexcept { return from(10); }

    // -1 to 1: from header format 12 the request's worm select takes the
    // place of the expansion's.
    [[nodiscard]] constexpr bool request_sets_worm_select() const noexcept { return within(-1, 2); }

    // Setup: the scheme's expansion.

    // 72 to 76: a recording whose header names no build comes from the first
    // build family.
    [[nodiscard]] constexpr bool headerless_recording_family_1() const noexcept { return within(72, 77); }

    // 82:... from the second.
    [[nodiscard]] constexpr bool headerless_recording_family_2() const noexcept { return within(82, 83); }

    // 82: a recording of build family 3 plays in the second emulation bucket,
    // not the first.
    [[nodiscard]] constexpr bool family_3_second_bucket() const noexcept { return within(82, 83); }

    // 82:... and so does one of build family 4.
    [[nodiscard]] constexpr bool family_4_second_bucket() const noexcept { return from(82); }

    // -2: the team weapons no longer change four more scheme bytes.
    [[nodiscard]] constexpr bool team_weapons_four_stores_dropped() const noexcept { return from(-2); }

    // -2: a strength before the logic split is ten times its value, not
    // fifteen.
    [[nodiscard]] constexpr bool strengths_by_ten() const noexcept { return from(-2); }

    // -2: the weapon parameters' bytes 0x3D and 0x3E no longer hold the
    // strength whole and a tenth of it (the logic split).
    [[nodiscard]] constexpr bool strength_bytes_unset() const noexcept { return from(-2); }

    // 77: the fuse's least is scheme byte 0xC1 less 5, not 30.
    [[nodiscard]] constexpr bool fuse_minimum_from_scheme() const noexcept { return from(77); }

    // 77: the worm select is the scheme's byte, not only whether it is
    // set.
    [[nodiscard]] constexpr bool worm_select_modes() const noexcept { return from(77); }

    // 58: the scheme's placed objects may give a count and a
    // kind.
    [[nodiscard]] constexpr bool placed_object_counts() const noexcept { return from(58); }

    // 498: a fourth crate kind shares the crates' chances.
    [[nodiscard]] constexpr bool fourth_crate_kind_shares() const noexcept { return from(498); }

    // Setup: the compatibility overrides.

    // 14: the teams of an alliance no longer each start its row
    // afresh.
    [[nodiscard]] constexpr bool alliance_rows_not_afresh() const noexcept { return from(14); }

    // 18:... and only the first team adds the scheme's ammunition.
    [[nodiscard]] constexpr bool first_team_adds_ammunition() const noexcept { return from(18); }

    // 58: the match keeps 250 mines, not 24.
    [[nodiscard]] constexpr bool many_mines_kept() const noexcept { return from(58); }

    // 484: with scheme byte 0x144 set the control rules are 10, not 9.
    [[nodiscard]] constexpr bool control_rules_10() const noexcept { return from(484); }

    // 78: explosions push projectiles unless the scheme says (read in one place).
    [[nodiscard]] constexpr bool explosions_push_projectiles_by_default() const noexcept { return within(78, 79); }

    // 80: the crates are hidden and a placed mine's fuse is drawn late unless
    // the scheme says.
    [[nodiscard]] constexpr bool hidden_crates_by_default() const noexcept { return from(80); }

    // 93: the Pneumatic Drill's push carries the worm's speed unless the
    // scheme says (read in one place).
    [[nodiscard]] constexpr bool drill_push_carries_speed_by_default() const noexcept { return within(93, 94); }

    // 92: a lasting fire's cooling is the scheme's word, not half of it.
    [[nodiscard]] constexpr bool fire_cooling_whole() const noexcept { return from(92); }

    // -2: the rope's aim is no longer unlimited by default.
    [[nodiscard]] constexpr bool rope_aim_limited_by_default() const noexcept { return from(-2); }

    // -1: drops no longer go past the shot limit by default.
    [[nodiscard]] constexpr bool drops_kept_to_shot_limit_by_default() const noexcept { return from(-1); }

    // 484: the terrain's overlap no longer phases by default.
    [[nodiscard]] constexpr bool terrain_overlap_solid_by_default() const noexcept { return from(484); }

    // 486: an emulation bucket of 0 becomes 35.
    [[nodiscard]] constexpr bool unset_emulation_bucket_newest() const noexcept { return from(486); }

    // Setup: the alliances' weapons.

    // 92: the utilities' and some weapons' scheme delays
    // count.
    [[nodiscard]] constexpr bool utility_delays_read() const noexcept { return from(92); }

    // 420:... and so do the last weapons'.
    [[nodiscard]] constexpr bool late_weapon_delays_read() const noexcept { return from(420); }

    // 406: a negative scheme delay is one lower.
    [[nodiscard]] constexpr bool negative_scheme_delays_lowered() const noexcept { return from(406); }

    // 53: the Scales of Justice keep their scheme delay.
    [[nodiscard]] constexpr bool scales_delay_read() const noexcept { return from(53); }

    // 21: a team's weapon goes to its alliance's opening team only, unless
    // each team starts the row afresh.
    [[nodiscard]] constexpr bool team_weapon_to_opening_team() const noexcept { return from(21); }

    // -2: a team weapon's amount is its second entry, not its first.
    [[nodiscard]] constexpr bool team_weapon_second_amount() const noexcept { return from(-2); }

    // Setup: the land's limits.

    // 72: a recording from a peer older than build 29 no longer caps the
    // water at 50 percent.
    [[nodiscard]] constexpr bool old_peer_water_uncapped() const noexcept { return from(72); }

    // 72: with the spawn gate closed, an island's spawn quota above 32 is its
    // limit.
    [[nodiscard]] constexpr bool quota_raises_spawn_limit() const noexcept { return from(72); }

    // 59: more than 18 worms raise the spawn limit to 300.
    [[nodiscard]] constexpr bool many_worms_raise_spawn_limit() const noexcept { return from(59); }

    // 58:... and so do placed objects.
    [[nodiscard]] constexpr bool placed_objects_raise_spawn_limit() const noexcept { return from(58); }

    // Setup: the participants' rules.

    // 72: the block's peer flag holds off checksum resyncs while player 0 owns
    // no team.
    [[nodiscard]] constexpr bool checksum_resync_flag() const noexcept { return from(72); }

    // 33: the checksum glyphs follow the logic version alone.
    [[nodiscard]] constexpr bool checksum_glyphs_by_version() const noexcept { return from(33); }

    // 43:... and WA 3.6.22's glyph numbers end.
    [[nodiscard]] constexpr bool checksum_glyphs_current() const noexcept { return from(43); }

    // 90: the worms' order is loose whatever the participants.
    [[nodiscard]] constexpr bool worm_order_loose_for_all() const noexcept { return from(90); }

    // 130: the standings weigh the worms' health whatever the
    // participants.
    [[nodiscard]] constexpr bool standings_weigh_health_for_all() const noexcept { return from(130); }

    // 129:... and without participants, unless the recording is older.
    [[nodiscard]] constexpr bool standings_weigh_health_unvoted() const noexcept { return from(129); }

    // 136: a turn's step no longer notifies the turn, whatever the
    // participants.
    [[nodiscard]] constexpr bool turn_step_notifies_for_none() const noexcept { return from(136); }

    // 182: a sheep is withheld whatever the participants.
    [[nodiscard]] constexpr bool sheep_withheld_for_all() const noexcept { return from(182); }

    // 175: below 182 the participants decide; before, no sheep is
    // withheld.
    [[nodiscard]] constexpr bool sheep_withheld_by_vote() const noexcept { return from(175); }

    // 84: the scatter is not mirrored whatever the participants.
    [[nodiscard]] constexpr bool scatter_mirrored_for_none() const noexcept { return from(84); }

    // 83:... and without participants it is (read in one place).
    [[nodiscard]] constexpr bool scatter_mirrored_unvoted() const noexcept { return within(83, 84); }

    // 259: the team state rule is off whatever the participants.
    [[nodiscard]] constexpr bool team_state_rule_for_none() const noexcept { return from(259); }

    // -1:... and below 259 on.
    [[nodiscard]] constexpr bool team_state_rule_for_all() const noexcept { return from(-1); }

    // 266: a cluster's drop no longer keeps its countdown whatever the
    // participants.
    [[nodiscard]] constexpr bool cluster_countdown_for_none() const noexcept { return from(266); }

    // 52:... and below 266 keeps it.
    [[nodiscard]] constexpr bool cluster_countdown_for_all() const noexcept { return from(52); }

    // 217: the team names are plain whatever the participants.
    [[nodiscard]] constexpr bool team_names_plain_for_all() const noexcept { return from(217); }

    // 210:... and without participants, unless the recording is older.
    [[nodiscard]] constexpr bool team_names_plain_unvoted() const noexcept { return from(210); }

    // 168: a '!' team's reaction marks are never shortened.
    [[nodiscard]] constexpr bool reaction_marks_short_for_none() const noexcept { return from(168); }

    // 329: crates are no longer picked up after the damage whatever the
    // participants.
    [[nodiscard]] constexpr bool pickups_after_damage_for_none() const noexcept { return from(329); }

    // 364: no participant is marked as below build 583.
    [[nodiscard]] constexpr bool old_participant_unmarked() const noexcept { return from(364); }

    // 132: the snapshot rule is off whatever the participants.
    [[nodiscard]] constexpr bool snapshot_rule_for_none() const noexcept { return from(132); }

    // -2:... and below 132 on.
    [[nodiscard]] constexpr bool snapshot_rule_for_all() const noexcept { return from(-2); }

    // 132: the snapshot's layout is the newest, 0, whatever the
    // participants.
    [[nodiscard]] constexpr bool snapshot_layout_newest() const noexcept { return from(132); }

    // Setup: the settings' last flags.

    // -2: the Nuclear Bomb's seal follows the win condition, not a vote.
    [[nodiscard]] constexpr bool nuclear_bomb_seal_unvoted() const noexcept { return from(-2); }

    // 78: the launch flags are set without a vote.
    [[nodiscard]] constexpr bool launch_flags_unvoted() const noexcept { return from(78); }

    // 301 to 307: the participants vote on whether the drops are
    // hidden.
    [[nodiscard]] constexpr bool hidden_drops_voted() const noexcept { return within(301, 308); }

    // Setup: the weapon table.

    // 31: the Mine Strike's mines are set off by layers 60, not 124.
    [[nodiscard]] constexpr bool mine_strike_mines_narrowed() const noexcept { return from(31); }

    // 33: the Homing Missile and the Mortar aim as themselves (before, as the
    // Homing Pigeon and the Bazooka), and the Bridge Kit's retreat time is 0
    // (before, -1).
    [[nodiscard]] constexpr bool missile_and_mortar_own_types() const noexcept { return from(33); }

    // 496: the Sheep Launcher's sheep flies and breaks up differently.
    [[nodiscard]] constexpr bool sheep_launcher_flight_changed() const noexcept { return from(496); }

    // 50: the weapons' cap is fixed, not the map's width.
    [[nodiscard]] constexpr bool weapon_cap_fixed() const noexcept { return from(50); }

    // -1: the Sheep's definition is copied after the categories, not right
    // after the seeds.
    [[nodiscard]] constexpr bool sheep_copied_late() const noexcept { return from(-1); }

    // 52: a repaired divisor shows no message.
    [[nodiscard]] constexpr bool divisor_repair_silent() const noexcept { return from(52); }

    // 10: the Super Sheep's ammunition is added to the Aqua Sheep's, not put
    // in its place.
    [[nodiscard]] constexpr bool aqua_sheep_ammo_added() const noexcept { return from(10); }

    // 406: a weapon blocked by the border keeps a negative
    // delay.
    [[nodiscard]] constexpr bool negative_delays_kept() const noexcept { return from(406); }

    // 42: a weapon not made available says why.
    [[nodiscard]] constexpr bool weapon_availability_states() const noexcept { return from(42); }

    // 210: endless turns withhold the Double Time.
    [[nodiscard]] constexpr bool endless_turns_withhold_double_time() const noexcept { return from(210); }

    // 77: only the weapons made available go in the weapon
    // bag.
    [[nodiscard]] constexpr bool weapon_bag_only_available() const noexcept { return from(77); }

    // 44: the level short girder's picture is cut down to 70 x 20.
    [[nodiscard]] constexpr bool level_girder_cut() const noexcept { return from(44); }

    // Setup: the match's data.

    // -2: the match builds a manager of another class over a shim and a
    // legacy object (only at it,
    // the match's start).
    [[nodiscard]] constexpr bool legacy_manager() const noexcept { return within(-2, -1); }

    // -1: a bordered map's playable region is no longer two pixels in.
    [[nodiscard]] constexpr bool border_not_inset() const noexcept { return from(-1); }

    // 51: how far a projectile may fly and how high a rain starts follow the
    // map.
    [[nodiscard]] constexpr bool projectile_limits_by_map() const noexcept { return from(51); }

    // 378: the water's surface is kept from going negative.
    [[nodiscard]] constexpr bool water_level_floored() const noexcept { return from(378); }

    // -1: the frame block's first word (FrameBlock::unknown_1) starts at
    // 2048, not 1792.
    [[nodiscard]] constexpr bool frame_unknown_1_wide() const noexcept { return from(-1); }

    // Effects.

    // -2: a hit worm's particles jitter, five draws each, their count by the
    // scheme's percent.
    [[nodiscard]] constexpr bool shed_particles_jitter() const noexcept { return from(-2); }

    // Match: commands and players.

    // 77: the round's end tells the manager message ROUND_END_BEGINS.
    [[nodiscard]] constexpr bool round_end_tells_manager() const noexcept { return from(77); }

    // 3: a player's leaving elects the one candidate left in the engine's
    // own first recordings too.
    [[nodiscard]] constexpr bool first_recordings_elect() const noexcept { return from(3); }

    // 17: a player's report decides by its code, not by the header format
    // alone (TEAM_STATUS's report).
    [[nodiscard]] constexpr bool reports_by_code() const noexcept { return from(17); }

    // View: the worms, the teams and the landscape.

    // 33: the landscape's checksum no longer adds the terrain art.
    [[nodiscard]] constexpr bool landscape_checksum_skips_art() const noexcept { return from(33); }

    // 131: a team is seen by its colour's bit in the local mask, not by its
    // player's mask.
    [[nodiscard]] constexpr bool teams_seen_by_colour() const noexcept { return from(131); }

    // -2: a Teleport placing a waiting worm draws the worm's outline at the
    // cursor.
    [[nodiscard]] constexpr bool teleport_target_outlined() const noexcept { return from(-2); }

    // 484: the laser sight shows while the worm's turn runs too.
    [[nodiscard]] constexpr bool laser_sight_during_turn() const noexcept { return from(484); }

    // 287: the flying rope's reach is checked for the wrap.
    [[nodiscard]] constexpr bool flying_rope_checks_wrap() const noexcept { return from(287); }

    // 56: the aim's glyph takes eight steps of the angle, not
    // six.
    [[nodiscard]] constexpr bool eight_aim_steps() const noexcept { return from(56); }

    // 93: two more glyphs lean with the slope.
    [[nodiscard]] constexpr bool more_glyphs_lean() const noexcept { return from(93); }

    // 8: a tumbling worm spins by its facing.
    [[nodiscard]] constexpr bool tumble_spins_by_facing() const noexcept { return from(8); }

    // 487: the jet pack's fuel shows over a worm without the turn while it
    // holds a charge.
    [[nodiscard]] constexpr bool fuel_shown_without_turn() const noexcept { return from(487); }

    // Input: the team's commands.

    // 31: the cursor stays within 4 pixels past the map's sides and 2 above
    // the water, not within the map and 24 above it.
    [[nodiscard]] constexpr bool wide_cursor() const noexcept { return from(31); }

    // -1: a girder is no longer tested against the landscape before it is
    // placed.
    [[nodiscard]] constexpr bool girder_click_untested() const noexcept { return from(-1); }

    // 2: a Teleport's click targets the cursor even where the worm does not
    // fit.
    [[nodiscard]] constexpr bool teleport_click_anywhere() const noexcept { return from(2); }

    // 385: under the super weapons a click while the worm flies launches
    // it.
    [[nodiscard]] constexpr bool flying_click_launches_super_weapon() const noexcept { return from(385); }

    // 51: a player sees every alliance it has a team in; before, a panel not
    // of its team's own alliance closes.
    [[nodiscard]] constexpr bool panel_shows_every_alliance() const noexcept { return from(51); }

    // 51: the panel opens whenever the team may choose (only at
    // it).
    [[nodiscard]] constexpr bool panel_always_opens() const noexcept { return within(51, 52); }

    // 406: a weapon held back by its delay is no longer shown in the
    // panel.
    [[nodiscard]] constexpr bool panel_hides_delayed() const noexcept { return from(406); }

    // 29: no tool is refused by the team's bits any longer.
    [[nodiscard]] constexpr bool tools_not_refused_by_bits() const noexcept { return from(29); }

    // 487: a team whose shots walk still reads the worm's keys; before, a
    // missing worm silences the held keys under
    // SettingsBlock::retreat_on_timeout.
    [[nodiscard]] constexpr bool walking_shot_reads_keys() const noexcept { return from(487); }

    // -1: the position lock's key works.
    [[nodiscard]] constexpr bool position_lock_key() const noexcept { return from(-1); }

    // 483: the worm's keys work while it aims with the cursor.
    [[nodiscard]] constexpr bool keys_while_cursor_aims() const noexcept { return from(483); }

    // 29: the lock-facing key works as the worm moves.
    [[nodiscard]] constexpr bool lock_facing_key() const noexcept { return from(29); }

    // 52: the chat's history keys stay in a network match of three or
    // more.
    [[nodiscard]] constexpr bool history_keys_online() const noexcept { return from(52); }

    // State: the stream's layouts.

    // -1: the objects write their blocks whole or without their last dwords;
    // before, in layouts wh-sim does not read.
    [[nodiscard]] constexpr bool current_stream_layouts() const noexcept { return from(FIRST_STREAM_VERSION); }

    // 60: the handle registry holds 1024 slots, not 256.
    [[nodiscard]] constexpr bool big_handle_registry() const noexcept { return from(BIG_REGISTRY_VERSION); }

    // 392: a worm writes its whole block.
    [[nodiscard]] constexpr bool whole_worm_block() const noexcept { return from(WHOLE_WORM_BLOCK_VERSION); }

    // 93:... before, all but its last dword.
    [[nodiscard]] constexpr bool worm_block_all_but_one() const noexcept { return from(93); }

    // 52:... before, all but its last two.
    [[nodiscard]] constexpr bool worm_block_all_but_two() const noexcept { return from(52); }

    // 30:... before, all but its last three; eight before it.
    [[nodiscard]] constexpr bool worm_block_all_but_three() const noexcept { return from(30); }

    // 30: a projectile writes its whole block, not without its last two
    // dwords.
    [[nodiscard]] constexpr bool whole_projectile_block() const noexcept { return from(30); }

    // 30: a mine writes its whole block, not without its last
    // dword.
    [[nodiscard]] constexpr bool whole_mine_block() const noexcept { return from(30); }

    // 41:... and an oil drum.
    [[nodiscard]] constexpr bool whole_oil_drum_block() const noexcept { return from(41); }

    // 41:... and a fire.
    [[nodiscard]] constexpr bool whole_fire_block() const noexcept { return from(41); }

    // 52:... and a gas cloud.
    [[nodiscard]] constexpr bool whole_gas_cloud_block() const noexcept { return from(52); }

    // 101: the random block and the manager's frame block are
    // whole.
    [[nodiscard]] constexpr bool whole_random_and_frame_blocks() const noexcept { return from(OLD_LAYOUTS_VERSION); }

    // 77: a team writes its whole block, not its first 0x50 bytes.
    [[nodiscard]] constexpr bool whole_team_block() const noexcept { return from(77); }

    // 80: a crate writes its whole block.
    [[nodiscard]] constexpr bool whole_crate_block() const noexcept { return from(80); }

    // 41:... before, with the team that set it off.
    [[nodiscard]] constexpr bool crate_block_names_trigger_team() const noexcept { return from(41); }

    // 301: the team region is followed by the weapon-drop flags, unless the
    // scheme hides them.
    [[nodiscard]] constexpr bool weapon_drop_flags_streamed() const noexcept { return from(WEAPON_DROP_FLAGS_VERSION); }

    // 497: the frame-time scale ends the hashed record.
    [[nodiscard]] constexpr bool frame_time_scale_streamed() const noexcept { return from(FRAME_TIME_SCALE_VERSION); }

    // Wormhead.

    // WORMHEAD_LOGIC_VERSION: the match plays by WORMHEAD's rules, and WA's at
    // their newest; the one place the WORMHEAD logic version is checked.
    [[nodiscard]] constexpr bool wormhead() const noexcept { return from(WORMHEAD_LOGIC_VERSION); }

private:
    [[nodiscard]] constexpr bool from(std::int32_t first) const noexcept { return version_ >= first; }

    [[nodiscard]] constexpr bool within(std::int32_t first, std::int32_t end) const noexcept {
        return version_ >= first && version_ < end;
    }

    [[nodiscard]] constexpr bool except(std::int32_t version) const noexcept { return version_ != version; }

    std::int32_t version_;
};

}  // namespace wh::sim
