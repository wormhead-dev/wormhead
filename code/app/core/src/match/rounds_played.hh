// SPDX-License-Identifier: GPL-3.0-or-later
// The rounds of a match played so far, as the pages between rounds show
// them, online on the lobby and offline on Match setup.
#pragma once

#include <wh/game/schemes/match_scheme.hh>

#include <cstdint>

namespace wh::app {

// The rounds of a match played so far: how many, whether the match is over,
// the colour of the last round's winner, -1 for a draw, and the wins a team
// needs to take the match, none (0) for a match of a single round.
struct RoundsPlayed {
    std::int32_t count = 0;
    bool match_over = false;
    std::int32_t winner = -1;
    std::int32_t needed = 0;

    bool operator==(const RoundsPlayed&) const = default;
};

// The rounds a team must win to take the match by `scheme`; none (0) when
// the match is a single round.
[[nodiscard]] std::int32_t scheme_wins_needed(const game::MatchScheme& scheme);

}  // namespace wh::app
