// SPDX-License-Identifier: GPL-3.0-or-later
// Oil drums: placed at the start. An explosion that pushes
// one, or close-combat pushes of 50 damage, set it off: at its next frame it
// explodes and bursts into fire.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>

namespace wh::sim {

// A drum under `owner` (the projectiles' listener)
// at (x, y); `settle` drops it to the ground below or the water. It takes a
// handle.
ObjectId construct_oil_drum(MatchState& match, ObjectId owner, math::Fixed x, math::Fixed y, bool settle);

}  // namespace wh::sim
