// SPDX-License-Identifier: GPL-3.0-or-later
// The hooks of WORMHEAD's simultaneous turn window in the manager's turn
// (wh/sim/state/realtime.hh).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/realtime.hh>

#include <cstdint>

namespace wh::sim {

// Starts every other team in play beside the turn's holder: its next worm
// (message NEXT_WORM), its turn's start (TURN_STARTS) and its started notice
// (TURN_STARTED), as the holder's turn got them. Nothing outside a
// simultaneous window, while worms are being placed or after a fault.
void start_realtime_turns(Manager& manager, MatchDelivery& delivery);

// Ends every team still playing in the window, the holder first, and closes
// the window when none is left.
void end_realtime_turns(Manager& manager, MatchDelivery& delivery);

// Ends one team's turn in the window: its TURN_ENDS, WORM_TURN_OVER and
// RETREAT_ENDS, and closes the window when it was the last team playing.
void end_realtime_team(Manager& manager, MatchDelivery& delivery, std::uint32_t team);

// Sets whether `team` may choose its worm now: the holder's choice is WA's
// frame flag, another playing team's its bit in the side state.
void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed);

// Whether a finished simultaneous window has settled: the physics and the
// losing-control countdown are at rest, and no team has a weapon's effects
// still running (TeamBlock::busy, walking shots or detonators). True outside
// simultaneous play.
[[nodiscard]] bool realtime_settled(const MatchState& match);

}  // namespace wh::sim
