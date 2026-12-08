// SPDX-License-Identifier: GPL-3.0-or-later
// What the worm's handler, physics responses and state machine share: the
// worm's own record in the match data, its state, and the state machine
// itself. Every function takes the worm with a
// delivery whose self is the worm.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/state/worm_state.hh>

#include <cstdint>

namespace wh::sim {

// The worm's state, kept in its entity's state field.
[[nodiscard]] inline WormState state_of(const Worm& worm) { return static_cast<WormState>(worm.entity.block.state); }

// Another worm's, from its entity block.
[[nodiscard]] inline WormState worm_state_of(const EntityBlock& block) { return static_cast<WormState>(block.state); }

[[nodiscard]] WormRecord& record_of(MatchState& match, const Worm& worm);

// The worm has its turn, is not ending it, is not
// mid-weapon and does not move.
[[nodiscard]] bool idle_with_turn(const Worm& worm, MatchState& match);

// The states CHARGING..138 a worm keeps its weapon out in (the turn stays
// active while it is in one).
[[nodiscard]] bool keeps_weapon_out(WormState state);

// The worm enters `state`. The animation, the collision layer and
// shape, the record's mirror of the state and the turn's activity follow.
void set_state(Worm& worm, WormState state, MatchDelivery& delivery);

// The worm puts its weapon away.
void drop_weapon(Worm& worm, MatchDelivery& delivery);

// Message FRAME's worm work; false when the worm was destroyed.
bool worm_frame(Worm& worm, MatchDelivery& delivery);

// In the frame: the icon of the weapon in hand shows over a worm on a rope, a
// bungee, a jet pack or a parachute, or aiming a weapon used in place that
// takes a while; a new icon pops up from nothing.
void show_weapon_icon(Worm& worm, const MatchState& match);

// Message PRE_PHYSICS's worm work: the scheme's idle-position capture and the wind
// on a flung worm.
void worm_pre_physics(Worm& worm, MatchDelivery& delivery);

// The worm's turn messages (worm_turn.cc); false for a message it leaves
// to the other cases.
bool receive_turn_message(Worm& worm, const Message& message, MatchDelivery& delivery);

// The worm leaves the match: its handle is released, its
// record's turn stops running, its drowning is uncounted, its team's worm
// bags and the tracked pairs forget it, and it leaves the world.
void destroy_worm(Worm& worm, MatchDelivery& delivery);

// Messages EXPLOSION and EXPLOSION_WARNING: an explosion reaches the worm, which was at
// (entry_x, entry_y) when the message came. The push flings it, the hit
// costs it health and sheds particles; a warning (EXPLOSION_WARNING) only readies a worm
// whose arc passes near.
void hit_by_explosion(Worm& worm, const Message& message, MatchDelivery& delivery, math::Fixed entry_x,
                      math::Fixed entry_y);

// Message PUSH: a close-combat weapon strikes the worm, which was at
// (entry_x, entry_y). Unless the scheme lets it through the striker's
// side, it takes the push once a frame, is thrown into the air and takes
// the damage; a swimming worm only takes the push.
void struck(Worm& worm, const Message& message, MatchDelivery& delivery, math::Fixed entry_x, math::Fixed entry_y);

// The worm's death: it explodes 10 pixels
// below where it is (strength 30), puffs of smoke rise along its name,
// and it leaves a gravestone, or its alliance's last weapons.
void blow_up(Worm& worm, MatchDelivery& delivery);

// The end of a worm whose death animation has played: it blows up, is gone
// (state DEAD), says its last line (`trigger` -3 fallen, -5 off the side)
// unless its team is passive, and leaves the match.
void die(Worm& worm, MatchDelivery& delivery, std::int32_t trigger);

}  // namespace wh::sim
