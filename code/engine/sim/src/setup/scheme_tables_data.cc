// SPDX-License-Identifier: GPL-3.0-or-later
// The tables the scheme expansion and its compatibility overrides read.
#include <setup/scheme_tables_data.hh>

#include <array>

namespace wh::sim::setup::scheme_tables {

namespace {

using ids::Weapon;

// clang-format off
// The four tiers' five strengths, back to back.
constexpr std::array<std::uint8_t, 20> STRENGTHS{
    80, 90, 100, 110, 120,  // tier A
    80, 90, 100, 110, 120,  // tier B
    50, 70, 100, 150, 200,  // tier C
    50, 70, 100, 130, 150,  // tier D
};

// Logic 29's three tiers: A and B share the first.
constexpr std::array<std::uint8_t, 15> LOGIC_29_STRENGTHS{
    80, 90, 100, 110, 120,  // tiers A and B
    50, 70, 100, 150, 200,  // tier C
    50, 70, 100, 130, 150,  // tier D
};

// Per weapon kind, the scheme slot the rows read it from.
constexpr std::array<WeaponSlot, 71> WEAPON_SLOTS{{
    {Weapon::NONE, 0, Reading::WEAPON},
    {Weapon::BAZOOKA, 0, Reading::WEAPON},
    {Weapon::HOMING_MISSILE, 1, Reading::WEAPON},
    {Weapon::MORTAR, 2, Reading::WEAPON},
    {Weapon::HOMING_PIGEON, 32, Reading::WEAPON},
    {Weapon::SHEEP_LAUNCHER, 36, Reading::WEAPON},
    {Weapon::GRENADE, 3, Reading::WEAPON},
    {Weapon::CLUSTER_BOMB, 4, Reading::WEAPON},
    {Weapon::BANANA_BOMB, 7, Reading::WEAPON},
    {Weapon::AXE, 20, Reading::WEAPON},
    {Weapon::EARTH_QUAKE, 4, Reading::SUPER_WEAPON},  // super weapon: earthquake
    {Weapon::SHOTGUN, 9, Reading::WEAPON},
    {Weapon::HANDGUN, 8, Reading::WEAPON},
    {Weapon::UZI, 10, Reading::WEAPON},
    {Weapon::MINIGUN, 11, Reading::WEAPON},
    {Weapon::LONGBOW, 12, Reading::WEAPON},
    {Weapon::FIRE_PUNCH, 16, Reading::WEAPON},
    {Weapon::DRAGON_BALL, 17, Reading::WEAPON},
    {Weapon::KAMIKAZE, 18, Reading::WEAPON},
    {Weapon::SUICIDE_BOMBER, 15, Reading::SUPER_WEAPON},
    {Weapon::PROD, 19, Reading::WEAPON},
    {Weapon::DYNAMITE, 28, Reading::WEAPON},
    {Weapon::MINE, 15, Reading::WEAPON},
    {Weapon::SHEEP, 29, Reading::WEAPON},
    {Weapon::SUPER_SHEEP, 37, Reading::WEAPON},
    {Weapon::AQUA_SHEEP, 37, Reading::DELAY_ONLY},  // super sheep
    {Weapon::MOLE_BOMB, 38, Reading::WEAPON},
    {Weapon::AIR_STRIKE, 13, Reading::WEAPON},
    {Weapon::NAPALM_STRIKE, 14, Reading::WEAPON},
    {Weapon::POSTAL_STRIKE, 17, Reading::SUPER_WEAPON},  // super weapon: mail strike
    {Weapon::MINE_STRIKE, 2, Reading::SUPER_WEAPON},
    {Weapon::MOLE_SQUADRON, 12, Reading::SUPER_WEAPON},
    {Weapon::BLOW_TORCH, 21, Reading::WEAPON},
    {Weapon::PNEUMATIC_DRILL, 22, Reading::WEAPON},
    {Weapon::GIRDER, 23, Reading::WEAPON},
    {Weapon::BASEBALL_BAT, 30, Reading::WEAPON},
    {Weapon::BRIDGEKIT, 3, Reading::SUPER_WEAPON},  // super weapon: girder starter pack
    {Weapon::NINJA_ROPE, 24, Reading::WEAPON},
    {Weapon::BUNGEE, 26, Reading::WEAPON},
    {Weapon::PARACHUTE, 25, Reading::WEAPON},
    {Weapon::TELEPORT, 27, Reading::WEAPON},
    {Weapon::SCALES, 5, Reading::SUPER_WEAPON},  // super weapon: scales of justice
    {Weapon::SUPER_BANANA, 1, Reading::SUPER_WEAPON},
    {Weapon::HOLY_GRENADE, 34, Reading::WEAPON},
    {Weapon::FLAME_THROWER, 31, Reading::WEAPON},
    {Weapon::SALLY_ARMY, 11, Reading::SUPER_WEAPON},  // super weapon: salvation army
    {Weapon::MB_BOMB, 13, Reading::SUPER_WEAPON},
    {Weapon::PETROL_BOMB, 6, Reading::WEAPON},
    {Weapon::SKUNK, 5, Reading::WEAPON},
    {Weapon::MING_VASE, 6, Reading::SUPER_WEAPON},
    {Weapon::SHEEP_STRIKE, 16, Reading::SUPER_WEAPON},
    {Weapon::CARPET_BOMB, 7, Reading::SUPER_WEAPON},
    {Weapon::MAD_COW, 33, Reading::WEAPON},
    {Weapon::OLD_WOMAN, 35, Reading::WEAPON},
    {Weapon::DONKEY, 14, Reading::SUPER_WEAPON},  // super weapon: concrete donkey
    {Weapon::NUCLEAR_BOMB, 9, Reading::SUPER_WEAPON},  // super weapon: indian nuclear test
    {Weapon::ARMAGEDDON, 18, Reading::SUPER_WEAPON},
    {Weapon::SKIP_GO, 0, Reading::NONE},
    {Weapon::SURRENDER, 0, Reading::NONE},
    {Weapon::SELECT_WORM, 10, Reading::SUPER_WEAPON},
    {Weapon::FREEZE, 0, Reading::SUPER_WEAPON},
    {Weapon::MAGIC_BULLET, 8, Reading::SUPER_WEAPON},
    {Weapon::JET_PACK, 39, Reading::UTILITY},
    {Weapon::LOWGRAVITY, 40, Reading::UTILITY},  // low gravity
    {Weapon::FASTWALK, 42, Reading::UTILITY},  // fast walk
    {Weapon::LASERSIGHT, 41, Reading::UTILITY},  // laser sight
    {Weapon::INVISIBILITY, 43, Reading::FROM_92},
    {Weapon::DAMAGEX2, 44, Reading::FROM_420},  // damage x2
    {Weapon::CRATESPY, 0, Reading::NOT_IN_SCHEME},
    {Weapon::DOUBLE_TIME, 0, Reading::NOT_STOCKED},
    {Weapon::CRATE_SHOWER, 0, Reading::NOT_IN_SCHEME},
}};

// Each slot sits at its kind's place, as weapon_slots() is read by kind.
consteval bool slots_in_kind_order() {
    for (std::size_t kind = 0; kind < WEAPON_SLOTS.size(); ++kind) {
        if (ids::weapon_index(WEAPON_SLOTS.at(kind).kind) != kind) {
            return false;
        }
    }

    return true;
}

static_assert(slots_in_kind_order());

// Per team weapon 0..7, its ammunition bonus below and from the logic
// version that changed it, and its weapon kind.
constexpr std::array<TeamWeaponBonus, 8> TEAM_WEAPON_BONUSES{{
    {.before = 1, .from = 1, .kind = Weapon::FLAME_THROWER},
    {.before = 3, .from = 3, .kind = Weapon::MOLE_BOMB},
    {.before = 1, .from = 1, .kind = Weapon::OLD_WOMAN},
    {.before = 1, .from = 2, .kind = Weapon::HOMING_PIGEON},
    {.before = 1, .from = 1, .kind = Weapon::SHEEP_LAUNCHER},
    {.before = 3, .from = 2, .kind = Weapon::MAD_COW},
    {.before = 1, .from = 1, .kind = Weapon::HOLY_GRENADE},
    {.before = 1, .from = 1, .kind = Weapon::SUPER_SHEEP},
}};
// clang-format on

}  // namespace

std::span<const std::uint8_t> strengths() { return STRENGTHS; }

std::span<const std::uint8_t> logic_29_strengths() { return LOGIC_29_STRENGTHS; }

std::span<const WeaponSlot, 71> weapon_slots() { return WEAPON_SLOTS; }

std::span<const TeamWeaponBonus, 8> team_weapon_bonuses() { return TEAM_WEAPON_BONUSES; }

}  // namespace wh::sim::setup::scheme_tables
