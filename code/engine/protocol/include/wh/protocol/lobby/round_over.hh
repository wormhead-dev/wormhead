// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- how a round of an online match ended, as a lobby,
// the host's or a player's, takes it from the round's match.
#pragma once

#include <cstdint>

namespace wh::protocol::lobby {

// How the round the host started ended, as the lobby decides after the round
// (wh::sim::setup::count_round).
enum class RoundEnd : std::uint8_t {
    UNFINISHED,  // end state 0 or 1: the client leaves
    NEXT_ROUND,  // the end screen
    MATCH_OVER,  // the match-over screen
};

struct RoundOver {
    RoundEnd end = RoundEnd::UNFINISHED;
    // The round's winner's alliance, as the winning team's roster entry holds
    // it: its teams' colour, -1 for none. The screen reports it to the host.
    std::int32_t winner_alliance = -1;
    // The win the lobby counts: every active team of the lobby with that
    // colour has one more.
    bool counted = false;

    friend bool operator==(const RoundOver&, const RoundOver&) = default;
};

}  // namespace wh::protocol::lobby
