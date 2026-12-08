// SPDX-License-Identifier: GPL-3.0-or-later
// The Jet Pack (weapon 62: aim style 4, type 23): its launch puts the worm
// in state JET_PACK, where the walking keys thrust it sideways and the up key
// lifts it against gravity, burning the scheme's fuel until it runs out or
// the worm lets go.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// State JET_PACK's entry: the flames out, the body tilted toward where the worm
// faces, and the tank filled with the weapon's fuel (its options' low byte,
// in whole units).
void enter_jet_pack(Worm& worm, const MatchState& match);

// The walking keys push the worm sideways by five sixths of gravity and
// turn it, the up key lifts it by five thirds of gravity, each lighting
// its flame; the speed is then held to the scheme's limit.
void jet_pack_keys(Worm& worm, MatchDelivery& delivery);

// State JET_PACK's frame: the body leans toward where the worm faces, the flames
// burn fuel (or count it when the tank is endless) and die down; an empty
// tank drops the worm to state IDLE.
void tick_jet_pack(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
