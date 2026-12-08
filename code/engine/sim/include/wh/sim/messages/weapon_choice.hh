// SPDX-License-Identifier: GPL-3.0-or-later
// Message SELECT_WEAPON, a weapon chosen for a team's worm, and WEAPON_SCAN, command 51's words
// again before the step's frame. Command 51 fills four words (16 bytes); the
// team's own picks send {team, worm, weapon, 0} in 1032 bytes.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

template <MessageId Id>
struct WeaponChoice {
    static constexpr MessageId ID = Id;
    std::int32_t team = 0;      // [0] 1..6
    std::int32_t worm = 0;      // [1] 1..8: the worm that takes it, and keeps a kept weapon
    ids::Weapon weapon = ids::Weapon::NONE;  // [2] range-checked where it is read
    std::int32_t announce = 0;  // [3] nonzero for a player's choice: the key counts, the status line
                                //     shows, the aim readies
    friend bool operator==(const WeaponChoice&, const WeaponChoice&) = default;
};

using SelectWeapon = WeaponChoice<MessageId::SELECT_WEAPON>;
using WeaponScan = WeaponChoice<MessageId::WEAPON_SCAN>;

static_assert(sizeof(SelectWeapon) == 16 && offsetof(SelectWeapon, worm) == 4 && offsetof(SelectWeapon, weapon) == 8 &&
              offsetof(SelectWeapon, announce) == 12);
static_assert(WordLayout<SelectWeapon> && MessageType<SelectWeapon> && MessageType<WeaponScan>);

}  // namespace wh::sim
