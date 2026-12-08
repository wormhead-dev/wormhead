// SPDX-License-Identifier: GPL-3.0-or-later
// Message EARTHQUAKE: a scheme event, the earth quakes.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct Earthquake {
    static constexpr MessageId ID = MessageId::EARTHQUAKE;
    std::int32_t seconds = 0;  // [0]
    std::int32_t active_team = 0;  // [1] whose turn it shakes
    friend bool operator==(const Earthquake&, const Earthquake&) = default;
};

static_assert(sizeof(Earthquake) == 8 && offsetof(Earthquake, seconds) == 0 && offsetof(Earthquake, active_team) == 4);
static_assert(WordLayout<Earthquake> && MessageType<Earthquake>);

}  // namespace wh::sim
