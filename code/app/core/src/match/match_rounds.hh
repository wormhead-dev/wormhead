// SPDX-License-Identifier: GPL-3.0-or-later
// An offline match between its rounds, as Match setup shows it.
#pragma once

#include <match/rounds_played.hh>

#include <cstdint>
#include <vector>

namespace wh::app {

// After a round of an offline match that went on (WA's offline screen in
// state 22) or ended it (state 23): the rounds played as the banner shows
// them, and each team's wins, in the order of the match's teams.
struct MatchRounds {
    RoundsPlayed played;
    std::vector<std::int32_t> wins;

    bool operator==(const MatchRounds&) const = default;
};

}  // namespace wh::app
