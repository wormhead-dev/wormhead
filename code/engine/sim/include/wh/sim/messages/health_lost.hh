// SPDX-License-Identifier: GPL-3.0-or-later
// Message HEALTH_LOST: a worm lost health (it and poison); the manager keeps the
// turn's damage and kill tallies.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct HealthLost {
    static constexpr MessageId ID = MessageId::HEALTH_LOST;
    std::int32_t team = 0;    // [0] the worm's team, 1..6
    std::int32_t worm = 0;    // [1] its slot, 1..8
    std::int32_t amount = 0;  // [2] the health it lost
    std::int32_t counts = 0;  // [3] nonzero: a loss that leaves it at 0 counts as a kill (0 for poison)
    friend bool operator==(const HealthLost&, const HealthLost&) = default;
};

static_assert(sizeof(HealthLost) == 16 && offsetof(HealthLost, worm) == 4 && offsetof(HealthLost, amount) == 8 &&
              offsetof(HealthLost, counts) == 12);
static_assert(WordLayout<HealthLost> && MessageType<HealthLost>);

}  // namespace wh::sim
