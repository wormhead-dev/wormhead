// SPDX-License-Identifier: GPL-3.0-or-later
// The Pneumatic Drill (state PNEUMATIC_DRILL): for the weapon's time the worm drills,
// now and then cutting a small hole below it and striking what is there; it
// sinks through the holes as the physics lets it fall.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/worm.hh>

namespace wh::sim {

// State PNEUMATIC_DRILL's entry: the drill's time from the weapon, and a worm at rest
// nudged so that it falls.
void enter_drill(Worm& worm, MatchState& match);

// The spray, every frame of state PNEUMATIC_DRILL.
void tick_drill(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
