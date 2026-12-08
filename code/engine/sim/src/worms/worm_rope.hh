// SPDX-License-Identifier: GPL-3.0-or-later
// The Ninja Rope (weapon 37: aim style 4, type 6): thrown from aim (state
// 112), from the air and again while flung, it flies out until it catches
// the landscape, and the worm swings on it (state NINJA_ROPE) as an entity on a
// line (world/line.hh). The keys swing the worm and wind the rope in and
// out.
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

// The rope flies out at `angle` (0
// straight down, a half turn straight up). The turn's first throw takes
// the scheme's count of ropes (options byte 0, one more), and its reach
// is 21/5 of options byte 1 in pixels.
void throw_rope(Worm& worm, std::int32_t angle, MatchDelivery& delivery);

// State SHOOTING_ROPE's entry: the worm throws the rope along its aim.
void enter_shooting_rope(Worm& worm, MatchDelivery& delivery);

// Every frame: the flying rope reaches 20 pixels further and catches the
// first solid pixel along it; held at 10 pixels or more, the worm hangs
// from it (state NINJA_ROPE), the turn's first rope counting as its shot. It
// falls when it flies too far, or the worm leaves the states it flies
// in.
void fly_rope(Worm& worm, MatchDelivery& delivery);

// State NINJA_ROPE's entry: the worm hangs, and with the ropes counted says how
// many it has left.
void enter_rope(Worm& worm, MatchDelivery& delivery);

// State NINJA_ROPE's frame: the body leans with the line; under the plain
// control rules the worm lets go once its turn is over.
void tick_rope(Worm& worm, MatchDelivery& delivery);

// The walking keys push the worm along its swing, up winds the rope in 4
// pixels and down lets it out, up to its reach.
void rope_keys(Worm& worm, MatchDelivery& delivery);

// The fire key in the air: with the rope in hand it is thrown, once a turn
// unless the scheme allows more (SettingsBlock::super_weapons, from rules 49).
void fire_in_air(Worm& worm, MatchDelivery& delivery);

// The fire key while the worm hangs on the jet pack, rope, bungee or
// parachute (it with).
void fire_while_hanging(Worm& worm, MatchDelivery& delivery);

// The jump key while the worm is flung, under the scheme's super weapons:
// the weapon in hand goes off as from a rope, and from level 2 as in the
// air.
void jump_while_flung(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
