// SPDX-License-Identifier: GPL-3.0-or-later
// Message UTILITY_EFFECT: a utility's effect, by its weapon kind: the Damage x2, the
// Crate Spy or the Double Time.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct UtilityEffect {
    static constexpr MessageId ID = MessageId::UTILITY_EFFECT;
    std::int32_t team = 0;  // [0] 1..6
    std::int32_t slot = 0;  // [1]
    ids::Weapon code = ids::Weapon::NONE;  // [2] the utility
    friend bool operator==(const UtilityEffect&, const UtilityEffect&) = default;
};

static_assert(sizeof(UtilityEffect) == 12 && offsetof(UtilityEffect, team) == 0 && offsetof(UtilityEffect, slot) == 4 &&
              offsetof(UtilityEffect, code) == 8);
static_assert(WordLayout<UtilityEffect> && MessageType<UtilityEffect>);

}  // namespace wh::sim
