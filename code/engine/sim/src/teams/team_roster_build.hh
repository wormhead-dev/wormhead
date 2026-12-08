// SPDX-License-Identifier: GPL-3.0-or-later
// The teams, their worms and the alliances' weapons as the match starts.
#pragma once

#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

namespace wh::sim {

// The match data's team region from the
// settings block: each alliance's ammunition and delays, each team's name,
// owner and worms (waiting to be placed, with the roster's health), the
// counts, and the setup's logic version and local player.
// Below logic 10 WA.exe copies the names with strcpy: through
// the terminator, leaving what follows; a team name of 16 puts its
// terminator on the next dword, and a name of no terminator is a stop.
void build_team_roster(const SettingsBlock& settings, MatchState& match);

}  // namespace wh::sim
