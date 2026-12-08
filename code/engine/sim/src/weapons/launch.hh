// SPDX-License-Identifier: GPL-3.0-or-later
// What a weapon's shot spawns: by the weapon's aim style and its options or
// type, a projectile, a mine, a cluster, or one of the worm's own weapon
// states; nothing for a mode or type it does not know, nor for the bungee,
// the parachute or Select Worm.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/projectile.hh>

namespace wh::sim {

// The delivering object is the firing worm.
void launch_shot(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

// The Nuclear Bomb goes off for `team`: the water rises by the weapon's options
// in pixels over eight seconds, the screen flashes for eight, and every worm
// takes the weapon's parameter as poison (bit 2) of the team. Its step sounds
// (7 and 30) are wh-audio's.
void detonate_nuclear_bomb(MatchDelivery& delivery, const WeaponDef& weapon, std::int32_t team);

}  // namespace wh::sim
