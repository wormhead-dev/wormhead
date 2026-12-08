// SPDX-License-Identifier: GPL-3.0-or-later
// Message WEAPON_USED: the turn's worm used its weapon (the game's fire), with its
// shots and burst as they stand after the shot.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct WeaponUsed {
    static constexpr MessageId ID = MessageId::WEAPON_USED;
    std::int32_t team = 0;             // [0]
    std::int32_t worm = 0;             // [1]
    std::int32_t shots = 0;            // [2] shots fired so far this turn
    std::int32_t shot_limit = 0;       // [3] shots the weapon allows a turn
    std::int32_t burst_shots = 0;      // [4] shots of the burst fired
    std::int32_t burst_length = 0;     // [5]
    std::int32_t repeats_pending = 0;  // [6] nonzero: a placement is still owed
    ids::Weapon weapon = ids::Weapon::NONE;  // [7] range-checked where it is read
    friend bool operator==(const WeaponUsed&, const WeaponUsed&) = default;
};

static_assert(sizeof(WeaponUsed) == 32 && offsetof(WeaponUsed, shots) == 8 && offsetof(WeaponUsed, shot_limit) == 12 &&
              offsetof(WeaponUsed, burst_shots) == 16 && offsetof(WeaponUsed, burst_length) == 20 &&
              offsetof(WeaponUsed, repeats_pending) == 24 && offsetof(WeaponUsed, weapon) == 28);
static_assert(WordLayout<WeaponUsed> && MessageType<WeaponUsed>);

}  // namespace wh::sim
