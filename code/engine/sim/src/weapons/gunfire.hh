// SPDX-License-Identifier: GPL-3.0-or-later
// Gunfire (aim style 1, firing mode 2: the Shotgun, the Handgun, the Uzi and
// the Minigun): each shot is a fan of pellets, and each pellet a ray from
// the muzzle that stops at the nearest entity or solid pixel. Where it stops
// it warns of an explosion (message EXPLOSION_WARNING) and strikes what is around
// (weapons/melee.hh); a pellet that stops at nothing throws smoke at the end
// of its range.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>

#include <cstdint>

namespace wh::sim {

// The delivering object is the firing worm; `shot` is its launch, the
// speed the unit aim.
void fire_gun(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& shot);

// The nearest entity a pellet from pixel (x, y) along the unit direction
// (dx, dy) passes within 16 pixels of (8 for layer 10's), more than 10 and
// less than `range` pixels on, on the layers of `layers`, and not through
// the scheme's phasing from 2 up; its distance in pixels, or -1.
[[nodiscard]] std::int32_t ray_to_entity(MatchState& match, ObjectId shooter, std::int32_t x, std::int32_t y,
                                         std::int32_t dx, std::int32_t dy, std::int32_t range, std::uint32_t layers);

}  // namespace wh::sim
