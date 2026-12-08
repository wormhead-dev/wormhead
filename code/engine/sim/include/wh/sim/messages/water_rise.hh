// SPDX-License-Identifier: GPL-3.0-or-later
// Message WATER_RISE: the water rises (sudden death's or the scheme's), by the first word over
// the second's seconds.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct WaterRise {
    static constexpr MessageId ID = MessageId::WATER_RISE;
    std::int32_t pixels = 0;  // [0]
    std::int32_t seconds = 0;  // [1]
    friend bool operator==(const WaterRise&, const WaterRise&) = default;
};

static_assert(sizeof(WaterRise) == 8 && offsetof(WaterRise, pixels) == 0 && offsetof(WaterRise, seconds) == 4);
static_assert(WordLayout<WaterRise> && MessageType<WaterRise>);

}  // namespace wh::sim
