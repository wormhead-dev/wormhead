// SPDX-License-Identifier: GPL-3.0-or-later
// The Parachute (weapon 39: aim style 4, type 12): opened by the fire key in
// the air, or by itself when a worm holding it falls fast. The worm drifts
// on the wind in state PARACHUTE (its wind scale the weapon's options in percent,
// its speed scaled by 0.8 a frame: the state change), the walking
// and aim keys push it, and it lands, or the frame closes it once the turn
// is over.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// The parachute opens: the worm
// enters state PARACHUTE, and the shot is taken and the weapon put away.
void open_parachute(Worm& worm, MatchDelivery& delivery);

// A worm falling fast opens the
// parachute in its hand while its turn runs (the game log's line is not the
// simulation's).
void open_held_parachute(Worm& worm, MatchDelivery& delivery);

// Each walking and aim key pushes the worm
// by half the gravity its way.
void parachute_keys(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
