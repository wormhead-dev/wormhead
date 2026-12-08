// SPDX-License-Identifier: GPL-3.0-or-later
// Message HEALTH_DROP: sudden death's toll on every worm: the health lost, never below 1; a
// negative toll takes each worm down to 1.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct HealthDrop {
    static constexpr MessageId ID = MessageId::HEALTH_DROP;
    std::int32_t toll = 0;  // [0]
    friend bool operator==(const HealthDrop&, const HealthDrop&) = default;
};

static_assert(sizeof(HealthDrop) == 4 && offsetof(HealthDrop, toll) == 0);
static_assert(WordLayout<HealthDrop> && MessageType<HealthDrop>);

}  // namespace wh::sim
