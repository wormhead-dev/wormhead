// SPDX-License-Identifier: GPL-3.0-or-later
// The players of a played recording (PlayerPresence): the engine's side of
// commands 6, 13, 43, 109 to 111 and 119 while a recording plays, and the
// host election a player's leaving runs.
#pragma once

#include <wh/sim/match.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// The match's reset and the team's turn reset: every player is in
// the match and none has left. With a host every other player is out of
// the election; without one, the players with a team may host.
void reset_presence(MatchState& match);

// Command 6: the player's leaving is noted.
void note_leaving(MatchState& match, std::int32_t player);

// The team checksum, command 13: a player's report; by the
// recording's header format and the logic version, the player leaves.
void report_player(MatchState& match, std::int32_t player, PeerReportCode code);

// The player leaves for `reason` (NONE and REASON_9
// change nothing). A player who may host leaves the election first.
void player_leaves(MatchState& match, std::int32_t player, LeaveReason reason);

// Command 119: the player quits, and leaves (LeaveReason::LEFT)
// unless a host is known and no team, or the last player's, is in play. True when a
// played recording's engine (before container format 17) ends the step there with its
// own frame (the dispatcher returns -2): the player whose team is in play is gone or
// disconnected, or between turns the next turn is not the host's. Otherwise the
// manager takes it.
bool player_quits(MatchState& match, Manager& manager, std::int32_t player);

// Command 43: the manager takes the command. Before
// container format 17 a played recording's engine first weighs the team's
// player's presence: the player leaves, the engine may assume the host left
// and the match is ending, or it keeps the command for later (true: the
// manager does not take it now). `flushed` is a kept command played from the
// queue. From 17 the presence is left as it is.
bool team_quits(MatchState& match, std::int32_t team, bool flushed = false);

// Command 43's queue, the presence's part: when every team is the host's,
// out of the match or waiting, the other players are taken out. The step
// then plays the waiting teams' quits.
void open_quit_queue(MatchState& match);

// The presence before the assumption comes
// back, and the frame is kept.
void cancel_end_assumption(MatchState& match);

// The engine's step before each command: while the engine assumes the host
// left, any command that does not fit it drops the assumption.
void check_end_assumption(MatchState& match, const Command& command);

}  // namespace wh::sim
