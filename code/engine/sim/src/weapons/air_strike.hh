// SPDX-License-Identifier: GPL-3.0-or-later
// Strikes (the cluster drop, class tag 17): a targeted weapon's flight
// across the map that drops mines or shots over its target.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/weapon_def.hh>

namespace wh::sim {

// It with the cluster drop's construction: a strike of `weapon` under the
// projectiles' launcher, for the worm's `launch`. A strike that drops
// all at once drops everything here and is gone.
void launch_air_strike(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

}  // namespace wh::sim
