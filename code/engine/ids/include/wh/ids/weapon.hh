// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::Weapon -- WA.exe 3.8.1's weapon kinds, 0 to 70: the place of
// each definition in the weapon table, the number the mission files and the
// match use. wh-sim plays them, wh-assets reads them from missions.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::ids {

inline constexpr std::size_t WEAPON_COUNT = 71;

// The weapon kinds, each definition's place in the table. Named as WA.exe
// names them: kind 1 has the string key GAME_BAZOOKA, kind 37
// GAME_NINJA_ROPE, and so on.
enum class Weapon : std::int32_t {
    NONE = 0,
    BAZOOKA = 1,
    HOMING_MISSILE = 2,
    MORTAR = 3,
    HOMING_PIGEON = 4,
    SHEEP_LAUNCHER = 5,
    GRENADE = 6,
    CLUSTER_BOMB = 7,
    BANANA_BOMB = 8,
    AXE = 9,
    EARTH_QUAKE = 10,
    SHOTGUN = 11,
    HANDGUN = 12,
    UZI = 13,
    MINIGUN = 14,
    LONGBOW = 15,
    FIRE_PUNCH = 16,
    DRAGON_BALL = 17,
    KAMIKAZE = 18,
    SUICIDE_BOMBER = 19,
    PROD = 20,
    DYNAMITE = 21,
    MINE = 22,
    SHEEP = 23,
    SUPER_SHEEP = 24,
    AQUA_SHEEP = 25,
    MOLE_BOMB = 26,
    AIR_STRIKE = 27,
    NAPALM_STRIKE = 28,
    POSTAL_STRIKE = 29,
    MINE_STRIKE = 30,
    MOLE_SQUADRON = 31,
    BLOW_TORCH = 32,
    PNEUMATIC_DRILL = 33,
    GIRDER = 34,
    BASEBALL_BAT = 35,
    BRIDGEKIT = 36,
    NINJA_ROPE = 37,
    BUNGEE = 38,
    PARACHUTE = 39,
    TELEPORT = 40,
    SCALES = 41,
    SUPER_BANANA = 42,
    HOLY_GRENADE = 43,
    FLAME_THROWER = 44,
    SALLY_ARMY = 45,
    MB_BOMB = 46,
    PETROL_BOMB = 47,
    SKUNK = 48,
    MING_VASE = 49,
    SHEEP_STRIKE = 50,
    CARPET_BOMB = 51,
    MAD_COW = 52,
    OLD_WOMAN = 53,
    DONKEY = 54,
    NUCLEAR_BOMB = 55,
    ARMAGEDDON = 56,
    SKIP_GO = 57,
    SURRENDER = 58,
    SELECT_WORM = 59,
    FREEZE = 60,
    MAGIC_BULLET = 61,
    JET_PACK = 62,
    LOWGRAVITY = 63,
    FASTWALK = 64,
    LASERSIGHT = 65,
    INVISIBILITY = 66,
    DAMAGEX2 = 67,
    CRATESPY = 68,
    DOUBLE_TIME = 69,
    CRATE_SHOWER = 70,
};

// A kind's place in a table of weapon_count entries.
constexpr std::size_t weapon_index(Weapon kind) { return static_cast<std::size_t>(std::to_underlying(kind)); }

}  // namespace wh::ids
