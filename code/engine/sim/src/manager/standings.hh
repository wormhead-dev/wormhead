// SPDX-License-Identifier: GPL-3.0-or-later
// The standings: the alliances and each one's teams ranked by health, with
// the health bars that follow it. WA.exe draws them as the team panel; the
// match keeps them because the turn's end waits for their swaps and drops and
// the bars are in the sync checksum. The frontend draws them from
// MatchState::transient.standings.
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// The alliances in the order the roster first names them, each with its
// teams in roster order; every health bar full.
void build_standings(MatchState& match);

// The standings' frame (its Tick,): every team's bar moves toward its
// health, then each list's swap and drop move on. Returns the volume of the
// last team bounce's sound, 4 times its speed (0 for none).
std::int32_t tick_standings(MatchState& match);

// A team started to drop since the standings' last frame (whose sound
// the manager's frame plays).
[[nodiscard]] bool standings_drop_began(const MatchState& match);

// Whether a list is out of order, and starting its swap;
// whether a beaten team is at a list's bottom, and starting its drop. A
// started drop queues the team's reaction.
[[nodiscard]] bool standings_need_reorder(const MatchState& match);
bool standings_begin_reorder(MatchState& match);
[[nodiscard]] bool standings_need_drop(const MatchState& match);
bool standings_begin_drop(MatchState& match);

// The team at the top of the standings, 0 for none.
[[nodiscard]] std::int32_t standings_leader(const MatchState& match);

}  // namespace wh::sim
