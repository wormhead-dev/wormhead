// SPDX-License-Identifier: GPL-3.0-or-later
// The Prod (aim style 4, type 9): its shot nudges what rests just in front of
// the worm.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>

namespace wh::sim {

// 6 pixels ahead of the launch, reaching 12 each way, kind 0, the weapon's
// damage and a push of its parameter in tenths at its angle in degrees from
// straight up, toward the way the worm faces. The delivering object is the
// worm.
void prod(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

}  // namespace wh::sim
