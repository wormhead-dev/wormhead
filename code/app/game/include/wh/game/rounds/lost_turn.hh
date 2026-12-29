// SPDX-License-Identifier: GPL-3.0-or-later
// What became of this machine's turn in a round of simultaneous turns when
// the others don't see it, or not all of it, or it ended before its time.
#pragma once

#include <cstdint>

namespace wh::game {

// Why the others don't see the player's turn, or not all of it, or why it ended
// before its time.
enum class TurnLoss : std::uint8_t {
    LEFT_OUT,   // this machine was not heard for too long
    CUT_SHORT,  // the recording was too large to send
    NOT_SENT,   // the recording could not be made or sent
    MINIMISED,  // the others waited long enough for a minimised window
    TIME_OVER,  // the round's longest time ran out on a slow machine
};

struct LostTurn {
    TurnLoss loss = TurnLoss::LEFT_OUT;
    std::uint32_t seconds_sent = 0;  // of a turn cut short

    friend bool operator==(const LostTurn&, const LostTurn&) = default;
};

}  // namespace wh::game
