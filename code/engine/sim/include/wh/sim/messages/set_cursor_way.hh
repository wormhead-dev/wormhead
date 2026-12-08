// SPDX-License-Identifier: GPL-3.0-or-later
// Message SET_CURSOR_WAY: the team keeps word 1 as its cursor arrow's
// way; the direction keys send it.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct SetCursorWay {
    static constexpr MessageId ID = MessageId::SET_CURSOR_WAY;
    std::int32_t team = 0;  // [0] 1..6
    std::int32_t direction = 0;  // [1] -1 or 1
    friend bool operator==(const SetCursorWay&, const SetCursorWay&) = default;
};

static_assert(sizeof(SetCursorWay) == 8 && offsetof(SetCursorWay, team) == 0 && offsetof(SetCursorWay, direction) == 4);
static_assert(WordLayout<SetCursorWay> && MessageType<SetCursorWay>);

}  // namespace wh::sim
