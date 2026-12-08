// SPDX-License-Identifier: GPL-3.0-or-later
// The Kamikaze (state KAMIKAZE): the worm flies along its aim, cutting a tunnel
// through the landscape and striking what it passes, until it runs out of
// flight against the landscape, leaves the map or is hurt, and explodes; in
// the water it drowns.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/worm.hh>

namespace wh::sim {

// State KAMIKAZE's entry: the flight's time from the weapon, the worm set on
// its whole pixel inside the map's borders, moving along the aim.
void enter_kamikaze(Worm& worm, MatchDelivery& delivery);

// What the rest of the worm's frame does after the flight's.
enum class KamikazeFlight {
    GOES_ON,  // the frame goes on
    STOPS,    // the frame stops here (the worm fell in the water)
    GONE,     // the worm exploded and is gone
};

// The splash watch, every frame of state KAMIKAZE.
KamikazeFlight tick_kamikaze(Worm& worm, MatchDelivery& delivery);

// The elimination watch, every frame of state SUICIDE_BOMBER, the Suicide
// Bomber: once its animation has played the worm gives off twenty clouds of
// gas, spends its health, says its last words and explodes. True when the
// worm is gone.
bool tick_suicide_bomber(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
