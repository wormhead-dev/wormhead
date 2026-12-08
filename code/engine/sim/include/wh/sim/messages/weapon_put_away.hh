// SPDX-License-Identifier: GPL-3.0-or-later
// Message WEAPON_PUT_AWAY: the worm is done with its weapon and the retreat
// starts.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct WeaponPutAway {
    static constexpr MessageId ID = MessageId::WEAPON_PUT_AWAY;
    std::int32_t team = 0;    // [0]
    std::int32_t worm = 0;    // [1]
    ids::Weapon weapon = ids::Weapon::NONE;  // [2] range-checked where it is read
    friend bool operator==(const WeaponPutAway&, const WeaponPutAway&) = default;
};

static_assert(sizeof(WeaponPutAway) == 12 && offsetof(WeaponPutAway, worm) == 4 &&
              offsetof(WeaponPutAway, weapon) == 8);
static_assert(WordLayout<WeaponPutAway> && MessageType<WeaponPutAway>);

}  // namespace wh::sim
