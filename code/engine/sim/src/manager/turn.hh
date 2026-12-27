// SPDX-License-Identifier: GPL-3.0-or-later
// The turn: who plays next, a turn's start and end, and the round's end
// (the manager's frame's helpers around).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/weapon_def.hh>
#include <wh/sim/state/worm_state.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

// Whether a team's turn starts with the choice of its worm.
[[nodiscard]] bool starts_with_worm_choice(MatchState& match, std::uint32_t team);

// The retreat a used weapon gives after `total`, the retreat so far: at least
// the scheme's retreat (SettingsBlock::retreat_seconds, by the rules), and at
// least its least (SettingsBlock::min_retreat_seconds) when its worm, in state
// `state`, keeps control (none for no worm).
[[nodiscard]] std::uint32_t weapon_retreat_ms(const MatchState& match, Weapon weapon, std::uint32_t total,
                                              std::optional<WormState> state);

// Both countdowns are raised to `frames` unless
// they have been held below -frames.
void hold_physics(MatchState& match, std::int32_t frames);

// The worm's turn-logic state is one where it is out of the player's
// hands (flying, falling, drowning...).
[[nodiscard]] bool worm_out_of_control(const MatchState& match, std::uint32_t team, std::uint32_t worm);

// A worm of a team still in play waits to be placed.
[[nodiscard]] bool worm_awaits_placement(const MatchState& match);

// A worm out of health that has not been blown up yet.
[[nodiscard]] bool dead_worm_standing(const Manager& manager, const MatchState& match);

// A worm whose damage this turn has not been shown yet.
[[nodiscard]] bool damage_to_show(const Manager& manager, const MatchState& match);

// The turn scheduler: seeds the cursors, picks the next team (0 for none)
// and moves them on, picks without moving them (keeping them meanwhile in
// ManagerTurnBlock::saved_cursors).
void seed_turn_cursors(Manager& manager, const MatchState& match);
std::int32_t next_turn_team(Manager& manager, MatchState& match);
std::int32_t peek_next_turn_team(Manager& manager, MatchState& match);
// The same pick, with its own copy of the cursors (outside the stream, so
// saved_cursors stays as it was) and kept.
std::int32_t peek_next_turn_team_keeping_spawn(Manager& manager, MatchState& match);

// The round-over test, and its count of the alliances with a team still in play.
[[nodiscard]] bool round_over(const Manager& manager, const MatchState& match);
[[nodiscard]] std::int32_t standing_alliances(const MatchState& match);

// The turn's start: `team`'s turn starts.
void start_turn(Manager& manager, MatchDelivery& delivery, std::int32_t team);

// The turn end's log line past its log line: the turn ends.
void end_turn(Manager& manager, MatchDelivery& delivery);

// The checks of the turn's end that may send messages and stop the
// update.
void request_replay(Manager& manager, MatchState& match);
std::int32_t surrender_lost_alliances(Manager& manager, MatchDelivery& delivery);
std::int32_t surrender_unprotected_alliances(Manager& manager, MatchDelivery& delivery);

// The damage figures show (message SHOW_DAMAGE), and a fallen worm's are dropped.
void show_damage(Manager& manager, MatchDelivery& delivery);

// The dead worm furthest left blows up (message COLLAPSE).
void blow_up_dead_worm(Manager& manager, MatchDelivery& delivery);

// Finishes the turn's shot statistics and clears pending reaction marks
// without queueing a status line.
void finish_turn_stats(Manager& manager, MatchState& match);

// The speech of the turn's end: a worm's queued reaction, the turn's
// outcome, a standing team at the round's end. Each returns whether it said
// something.
bool say_queued_reaction(Manager& manager, MatchDelivery& delivery);
bool react_to_turn(Manager& manager, MatchDelivery& delivery);
bool announce_standing_team(Manager& manager, MatchDelivery& delivery);

// While a recording of two players or more
// plays, every team still in whose player is out of the match, its leaving
// not noted, surrenders (message SURRENDER) and says so. How many did.
std::int32_t surrender_absent_teams(Manager& manager, MatchDelivery& delivery);

}  // namespace wh::sim
