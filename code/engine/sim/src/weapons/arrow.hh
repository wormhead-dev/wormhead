// SPDX-License-Identifier: GPL-3.0-or-later
// The Longbow's arrows (the object, sprite arrow.spr): shot at a fixed
// speed, they fly straight, without wind or gravity, until they hit
// something. What they hit takes a push; the landscape takes the arrow,
// whose picture becomes landscape where it sticks.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/weapon_def.hh>

namespace wh::sim {

// The Longbow's shot, under the projectiles' listener, unless the weapons
// already flying weigh too much (past 700, an arrow weighing 2). The
// delivering worm fired it.
void shoot_arrow(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

// When it runs into something: the physics moved it into `other`, which takes the arrow's
// push; the arrow is done at the end of its frame.
bool arrow_confirm_hit(Arrow& arrow, ObjectId other, MatchDelivery& delivery);

// In or out of the water: it went into or out of the water: the entity's splash, a
// twentieth as loud.
void arrow_splash(const Arrow& arrow, MatchDelivery& delivery);

}  // namespace wh::sim
