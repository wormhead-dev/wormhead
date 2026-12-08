// SPDX-License-Identifier: GPL-3.0-or-later
// The Dragon Ball (class tag 26): thrown straight across from the worm, it
// pushes the first worm or object it reaches and bursts.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/weapon_def.hh>

namespace wh::sim {

// It with its constructor: a Dragon Ball of `weapon` under the
// projectiles' launcher, from the worm's `launch`.
void throw_dragon_ball(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

}  // namespace wh::sim
