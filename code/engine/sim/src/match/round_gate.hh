// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's side of the gate between two rounds (wh/sim/state/round_gate.hh).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/messages/message.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// An alliance pools its shares when its last worm leaves a weapons
// crate. All other shares return together when the last turn ends.
void return_alliance_stock(MatchState& match, std::size_t alliance);
void return_round_stock(MatchState& match);

// The next turn is ready to start: the match waits for its round to open.
void wait_for_round(Manager& manager, MatchState& match);

// Whether an opened round's turn may start now. When another worm is to be
// placed than the one the round was for (its team has left meanwhile), the
// match waits again, for a round of that worm's team.
[[nodiscard]] bool pass_round_gate(Manager& manager, MatchState& match);

// Counts a step of the round under way, and ends the turns that outlast it
// (round_longest_frames).
void run_round_time(Manager& manager, MatchDelivery& delivery);

// Whether the round under way has lasted as long as one may.
[[nodiscard]] bool round_overdue(const MatchState& match);

// Command OPEN_ROUND, which only a waiting match hears.
void receive_open_round(MatchState& match, const Message& message);

// Command TURN_TIME_UP.
void receive_turn_time_up(Manager& manager, MatchState& match, const Message& message);

// The gate's part of the match's checksum: 0 for a match without one.
[[nodiscard]] std::uint32_t round_gate_checksum(const MatchState& match);

}  // namespace wh::sim
