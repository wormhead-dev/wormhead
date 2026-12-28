// SPDX-License-Identifier: GPL-3.0-or-later
// The commands of WORMHEAD's online rounds (wh/sim/state/round_gate.hh). WA.exe
// has neither.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct OpenRound {
    static constexpr MessageId ID = MessageId::OPEN_ROUND;
    std::int32_t teams = 0;  // [0] the teams that go on with the turn (team k as bit k - 1)
    friend bool operator==(const OpenRound&, const OpenRound&) = default;
};

struct TurnTimeUp {
    static constexpr MessageId ID = MessageId::TURN_TIME_UP;
    std::int32_t team = 0;  // [0] 1..6
    friend bool operator==(const TurnTimeUp&, const TurnTimeUp&) = default;
};

static_assert(WordLayout<OpenRound> && MessageType<OpenRound>);
static_assert(WordLayout<TurnTimeUp> && MessageType<TurnTimeUp>);

}  // namespace wh::sim
