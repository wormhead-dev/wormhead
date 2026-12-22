// SPDX-License-Identifier: GPL-3.0-or-later
// The hooks of WORMHEAD's simultaneous turn window in the manager's turn
// (wh/sim/state/simultaneous_turns.hh).
#pragma once

#include <match/handlers.hh>

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>

namespace wh::sim {

// Starts every other team in play beside the turn's holder: its next worm
// (message NEXT_WORM), its turn's start (TURN_STARTS) and its started notice
// (TURN_STARTED), as the holder's turn got them. Nothing outside a
// simultaneous window, while worms are being placed or after a fault.
void start_simultaneous_turns(Manager& manager, MatchDelivery& delivery);

// Ends every team still playing in the window, the holder first, and closes
// the window when none is left.
void end_simultaneous_turns(Manager& manager, MatchDelivery& delivery);

// Ends one team's turn in the window: its TURN_ENDS, WORM_TURN_OVER and
// RETREAT_ENDS, and closes the window when it was the last team playing.
void end_simultaneous_team(Manager& manager, MatchDelivery& delivery, std::uint32_t team);

// Sets whether `team` may choose its worm now: the holder's choice is WA's
// frame flag, another playing team's its bit in the side state.
void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed);

// Whether a finished simultaneous window has settled: the physics and the
// losing-control countdown are at rest, and no team has a weapon's effects
// still running (TeamBlock::busy, walking shots or detonators). True outside
// simultaneous play.
[[nodiscard]] bool simultaneous_settled(const MatchState& match);

// Reserves the ammo of `team`'s shot with `weapon` in a simultaneous window:
// true when the team already holds that shot's reservation, else when its
// alliance has ammo, takes one and records it; false when none is left.
[[nodiscard]] bool reserve_simultaneous_ammo(MatchState& match, std::uint32_t team, ids::Weapon weapon);

// Whether `team`'s shot with `weapon` may still start in a simultaneous
// window: the team already reserved it, or its alliance has ammo left. True
// outside simultaneous play.
[[nodiscard]] bool simultaneous_shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon);

// Takes `team`'s recorded ammo reservation, if any: the ammo was already
// taken at the shot, so a later deduction is skipped. True when one was held.
[[nodiscard]] bool take_simultaneous_ammo(MatchState& match, std::uint32_t team);

// Counts `team`'s pending fired shot into its shooter's statistics and clears
// the pending shot marks. Doing nothing outside active simultaneous side state
// or for a team past the six.
void finish_simultaneous_team_shot(MatchState& match, std::uint32_t team);

// Counts each playing team's fired shot in the window into its worm's shot
// statistics once the window's damage has settled, and clears the marks.
void finish_simultaneous_shot_stats(MatchState& match);

// Whether a simultaneous window whose time expired refuses `team`'s action
// `id`: only finishing a running action or moving in a legitimate retreat is
// let through.
[[nodiscard]] bool simultaneous_blocks_action(MatchState& match, std::uint32_t team, MessageId id);

}  // namespace wh::sim
