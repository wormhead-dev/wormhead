// SPDX-License-Identifier: GPL-3.0-or-later
// The tables the scheme expansion and its compatibility overrides read
// (scheme_tables_data.cc).
#pragma once

#include <wh/ids/weapon.hh>

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim::setup::scheme_tables {

// The strengths a weapon's scheme power picks: tiers A, B, C and D of five
// each, back to back, so an index past a tier's five reads on into the next.
// Before the first an index reads 0.
[[nodiscard]] std::span<const std::uint8_t> strengths();
// Logic 29's strengths: three tiers of five, A and B sharing the first.
[[nodiscard]] std::span<const std::uint8_t> logic_29_strengths();

// How the alliance rows read a weapon kind's ammunition and delay.
enum class Reading : std::uint8_t {
    WEAPON = 0,
    DELAY_ONLY = 1,  // its ammunition is not added
    NONE = 2,
    UTILITY = 3,  // its delay from logic 92
    NOT_STOCKED = 4,
    FROM_420 = 5,       // its delay from logic 420
    FROM_92 = 6,        // its delay from logic 92
    NOT_IN_SCHEME = 7,  // the scheme has no slot for it: zero
    SUPER_WEAPON = 8,
};

// A weapon kind's slot among the scheme's weapons, or its super weapons when
// it reads as a SUPER_WEAPON.
struct WeaponSlot {
    ids::Weapon kind = ids::Weapon::NONE;
    std::uint8_t index = 0;
    Reading reading = Reading::WEAPON;
};

// Per weapon kind 0..70.
[[nodiscard]] std::span<const WeaponSlot, 71> weapon_slots();

// A team weapon's ammunition bonus, below and from the logic version that
// changed it (Rules::team_weapon_second_amount), and the kind it goes to.
struct TeamWeaponBonus {
    std::int32_t before = 0;
    std::int32_t from = 0;
    ids::Weapon kind = ids::Weapon::NONE;
};

// Per team weapon 0..7.
[[nodiscard]] std::span<const TeamWeaponBonus, 8> team_weapon_bonuses();

}  // namespace wh::sim::setup::scheme_tables
