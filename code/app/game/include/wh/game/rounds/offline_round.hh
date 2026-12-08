// SPDX-License-Identifier: GPL-3.0-or-later
// How a round of an offline match ended, and what its next round starts from.
#pragma once

#include <wh/game/rounds/played_round.hh>
#include <wh/sim/setup/next_round.hh>

#include <cstdint>
#include <optional>

namespace wh::game {

// After a match on WA's offline screen (the first round or another): where the
// front end goes, the seed the next round starts with, and the round played.
struct OfflineRoundEnd {
    // QUIT for a round that didn't end: back to Match setup.
    sim::setup::RoundOutcome outcome = sim::setup::RoundOutcome::QUIT;
    // The rolling seed for the next round: a library map's next seed, which the
    // screen picks after each round the match goes on from, else what the
    // round's setup rolled it on to.
    std::uint32_t rolling_seed = 0;
    // The colour of the round's winner, the top team of its standings, which
    // the screen after it shows: -1 for a round with none.
    std::int32_t winner = -1;
    // The round, counted, for the next round or the match's end: none for a
    // round that didn't end.
    std::optional<PlayedRound> played;
};

}  // namespace wh::game
