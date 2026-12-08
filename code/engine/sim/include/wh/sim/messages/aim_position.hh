// SPDX-License-Identifier: GPL-3.0-or-later
// Message AIM_POSITION: where the cursor of a weapon aimed at a point is, in whole
// pixels (the team's producers, send it as command 17).
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct AimPosition {
    static constexpr MessageId ID = MessageId::AIM_POSITION;
    std::int32_t team = 0;  // [0] 1..6
    std::int32_t x = 0;     // [1]
    std::int32_t y = 0;     // [2]
    friend bool operator==(const AimPosition&, const AimPosition&) = default;
};

static_assert(sizeof(AimPosition) == 12 && offsetof(AimPosition, x) == 4 && offsetof(AimPosition, y) == 8);
static_assert(WordLayout<AimPosition> && MessageType<AimPosition>);

}  // namespace wh::sim
