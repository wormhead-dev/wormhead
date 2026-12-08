// SPDX-License-Identifier: GPL-3.0-or-later
// Message TURN_TIME_EXTENDED: a team's turn grows (a Double Time); a walking shot's fuse
// grows with it by amount / doublings.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct TurnTimeExtended {
    static constexpr MessageId ID = MessageId::TURN_TIME_EXTENDED;
    std::int32_t team = 0;  // [0] 1..6
    std::int32_t amount = 0;  // [1] the doublings added; negative: endless
    std::int32_t doublings = 0;  // [2] the turn's doublings with them
    friend bool operator==(const TurnTimeExtended&, const TurnTimeExtended&) = default;
};

static_assert(sizeof(TurnTimeExtended) == 12 && offsetof(TurnTimeExtended, team) == 0 &&
              offsetof(TurnTimeExtended, amount) == 4 && offsetof(TurnTimeExtended, doublings) == 8);
static_assert(WordLayout<TurnTimeExtended> && MessageType<TurnTimeExtended>);

}  // namespace wh::sim
