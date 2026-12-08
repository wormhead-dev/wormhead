// SPDX-License-Identifier: GPL-3.0-or-later
// What the weapon in hand's definition says about how it is aimed and what
// its status line shows.
#pragma once

#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/team.hh>
#include <wh/sim/state/weapon_def.hh>

namespace wh::sim {

[[nodiscard]] WeaponTraits weapon_traits(const WeaponDef& weapon);

// The super weapons, the list also marks: the Earth Quake, the Suicide
// Bomber, the Postal and Mine Strikes, the Mole Squadron, the Bridge Kit,
// the Scales, the Super Banana, the Salvation Army, the MB Bomb, the Ming
// Vase, the Sheep Strike, the Carpet Bomb, the Donkey, the Nuclear Bomb,
// Armageddon, Freeze and the Magic Bullet; the Select Worm too when
// `select_worm_super` is set. The weapon drops leave them out; a dead
// alliance's crate takes them, with the utilities.
[[nodiscard]] bool super_weapon(Weapon weapon, bool select_worm_super);

// Two more fixed lists, whose uses the worms' records count
// (WormRecord::use_counts[2] and [1]).
[[nodiscard]] bool weapon_stat_group_a(Weapon weapon);
[[nodiscard]] bool weapon_stat_group_b(Weapon weapon);

}  // namespace wh::sim
