// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::app {

// Whether the lobby has a place for one more bot, or why it has none.
enum class BotPlace : std::uint8_t {
    // Bots don't play the game's kind of match: only one of WORMHEAD rules
    // has any.
    NONE,
    FREE,
    // The rules' turns come one after another, and bots play simultaneous
    // turns alone.
    TURNS,
    // Every team's or every player's place is taken.
    FULL,
    // The game takes no more players, once its first match started.
    CLOSED,
};

}  // namespace wh::app
