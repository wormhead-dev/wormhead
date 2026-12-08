// SPDX-License-Identifier: GPL-3.0-or-later
// Message SET_TARGET, the cursor's target, and TARGET_SCAN, command 50's words again before
// the step's frame. Command 50 fills five words (20 bytes).
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

template <MessageId Id>
struct TargetChoice {
    static constexpr MessageId ID = Id;
    std::int32_t team = 0;       // [0] 1..6
    std::int32_t worm = 0;       // [1] 1..8
    std::int16_t target_x = 0;   // [2] low half: pixels (WA.exe reads it signed)
    std::int16_t target_y = 0;   // [2] high half
    std::int32_t direction = 0;  // [3] -1 or 1
    std::int32_t handle = 0;     // [4] up to 18
    friend bool operator==(const TargetChoice&, const TargetChoice&) = default;
};

using SetTarget = TargetChoice<MessageId::SET_TARGET>;
using TargetScan = TargetChoice<MessageId::TARGET_SCAN>;

static_assert(sizeof(SetTarget) == 20 && offsetof(SetTarget, worm) == 4 && offsetof(SetTarget, target_x) == 8 &&
              offsetof(SetTarget, target_y) == 10 && offsetof(SetTarget, direction) == 12 &&
              offsetof(SetTarget, handle) == 16);
static_assert(WordLayout<SetTarget> && MessageType<SetTarget> && MessageType<TargetScan>);

}  // namespace wh::sim
