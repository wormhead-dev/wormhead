// SPDX-License-Identifier: GPL-3.0-or-later
// Message SET_TARGET_HANDLE: the team keeps word 1 as its cursor's
// target picture; the girder keys send it.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct SetTargetHandle {
    static constexpr MessageId ID = MessageId::SET_TARGET_HANDLE;
    std::int32_t team = 0;  // [0] 1..6
    std::int32_t value = 0;  // [1]
    friend bool operator==(const SetTargetHandle&, const SetTargetHandle&) = default;
};

static_assert(sizeof(SetTargetHandle) == 8 && offsetof(SetTargetHandle, team) == 0 &&
              offsetof(SetTargetHandle, value) == 4);
static_assert(WordLayout<SetTargetHandle> && MessageType<SetTargetHandle>);

}  // namespace wh::sim
