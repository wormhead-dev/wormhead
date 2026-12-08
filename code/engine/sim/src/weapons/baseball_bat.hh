// SPDX-License-Identifier: GPL-3.0-or-later
// The Baseball Bat (aim style 4, type 2): its shot strikes what rests in front
// of the worm along the aim.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>

namespace wh::sim {

// 26 pixels ahead of the launch, reaching 26 sideways and 30 up or down,
// kind 6, the weapon's damage and a push of its parameter in tenths along
// the launch's direction. The delivering object is the worm.
void swing_bat(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

}  // namespace wh::sim
