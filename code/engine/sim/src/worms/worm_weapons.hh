// SPDX-License-Identifier: GPL-3.0-or-later
// The worm and its weapon: the weapon's choice and settings (messages
// SET_FUSE to SELECT_WEAPON), its aim, the fire key (message FIRE) and its
// release (FIRE_RELEASED), and the weapon states: AIMING, CHARGING, the shot
// (FIRING and FIRING_AGAIN), RECOIL and the pause between a burst's shots
// (BURST_PAUSE).
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/state/worm_state.hh>

#include <cstdint>

namespace wh::sim {

// The weapon in the worm's hand, or null for none (which WA.exe keeps
// in step with the weapon's kind).
[[nodiscard]] const WeaponDef* weapon_in_hand(const Worm& worm, const MatchState& match);

// The states in which the fire key uses the weapon in hand: from the aim, in
// the air, and hanging on the jet pack, rope, bungee or parachute. The fire
// key that stops a drill or a torch, or throws the rope again while flung, is
// not among them.
[[nodiscard]] bool fire_uses_weapon(WormState state);

// The weapon's status line on the message
// board.
void post_weapon_status(Worm& worm, MatchDelivery& delivery);

// It for the worm's cursor: whether the girder of its target's handle fits
// on the target's whole pixel (the words' high halves).
[[nodiscard]] bool girder_target_fits(Worm& worm, MatchDelivery& delivery);

// The sprite that shows the weapon held and aimed, 0 for none.
[[nodiscard]] std::int32_t aim_glyph(const WeaponDef& weapon);

// The turn's worm has acted; the sync point takes the turn's snapshot,
// unless a replay plays.
void mark_turn_ready(MatchState& match);

// The Ninja Rope's aim limits by its swing setting (options byte 2): from
// 0.2, 0.5 or 0.75 of the way up to straight up.
[[nodiscard]] std::int32_t limit_rope_aim(std::int32_t aim, const MatchState& match);

// The shot leaves: the launch from the aim, the manager hears message
// 73, the worm's record counts the weapon, and the weapon's launcher
// spawns the shot.
void fire(Worm& worm, MatchDelivery& delivery);

// The weapons used in flight, from a rope, the jet pack or the air: the turn
// gets one more shot, a burst of one, and the weapon is put away after
// unless a burst goes on. The caller has checked the weapon and
// marked the turn ready.
// - A charged weapon leaves along the worm's own speed, with a
//   24th of it as its power, straight down when the worm hardly moves.
void drop_charged_shot(Worm& worm, MatchDelivery& delivery);
// - A placed weapon, within the turn's shot limit unless the
// scheme lets a burst pass it; a burst repeats by itself.
//   Whether it was dropped.
bool drop_placed_weapon(Worm& worm, MatchDelivery& delivery);
// - A targeted weapon.
void fire_targeted_in_flight(Worm& worm, MatchDelivery& delivery);
// - A weapon used in place; the weapon stays out when it changed
//   the worm's state or shots are left, and for the Surrender and the Skip
//   Go from logic version 101.
void use_in_place_in_flight(Worm& worm, MatchDelivery& delivery);

// Messages FIRE, FIRE_RELEASED and SET_FUSE..51; false for any other.
bool receive_weapon_message(Worm& worm, const Message& message, MatchDelivery& delivery);

// The up and down keys turn the aim of the weapon in hand.
void aim(Worm& worm, MatchDelivery& delivery);

// Every frame while the worm shows its weapon, the weapon's sprite follows
// the aim and the shown aim eases toward it.
void ease_aim(Worm& worm, MatchState& match);

// The weapon states' entries, with the animation frame (glyph, value) the
// worm was showing.
void enter_aiming(Worm& worm, WormState previous_state, MatchState& match);  // 103,
void enter_firing(Worm& worm, std::int32_t previous_glyph, MatchDelivery& delivery);  // 105 and 138,
void enter_recoil(Worm& worm, std::int32_t previous_value, MatchState& match);  // 106,
void enter_between_shots(Worm& worm, std::int32_t previous_glyph, std::int32_t previous_value,
                         MatchState& match);  // 107,

// The launch's position and direction: from the worm, along the aim, the
// direction a unit vector, by the weapon's aim style and type. A weapon of
// aim style 1 draws a match random number for its waver.
struct LaunchAim {
    math::Fixed x;
    math::Fixed y;
    math::Fixed dx;
    math::Fixed dy;
};

[[nodiscard]] LaunchAim launch_aim(Worm& worm, const WeaponDef& weapon, MatchState& match);

// The shot from a launch the caller worked out.
void fire_from(Worm& worm, const LaunchAim& aimed, MatchDelivery& delivery);

// Their frames (the game's switch).
void tick_charge(Worm& worm, MatchDelivery& delivery);  // 104,
void tick_firing(Worm& worm, MatchDelivery& delivery);  // 105 and 138,
void tick_recoil(Worm& worm, MatchDelivery& delivery);  // 106,
void tick_between_shots(Worm& worm, MatchDelivery& delivery);  // 107,

// Every frame: a repeated placed weapon's burst fires its next shot every 500
// ms, and once all are out the weapon is put away.
void tick_repeats(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
