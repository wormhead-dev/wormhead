// SPDX-License-Identifier: GPL-3.0-or-later
// Realtime play's hooks in the manager's turn (wh/sim/state/realtime.h).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/realtime.hh>

#include <cstdint>

namespace wh::sim {

// Whether a realtime rule is in play.
[[nodiscard]] bool realtime_active(const MatchState& match);
[[nodiscard]] bool realtime_race(const MatchState& match);
// Whether the race itself is under way, rather than a placement turn.
[[nodiscard]] bool race_turn(const MatchState& match);
void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed);

// The end of the holder's turn's start under the rule: every other
// team still in play gets its next worm (message 67), its turn's start (52)
// and its started notice (56), as the holder did. Not while worms are being
// placed. Nothing without the rule.
void start_realtime_turns(Manager& manager, MatchDelivery& delivery);

// The holder's turn's end under the rule: each team the rule
// started hears 55, 57 and 61 after the holder. Nothing without the rule.
void end_realtime_turns(MatchDelivery& delivery);

// Replace a fallen peer's worm or end only that peer's turn.
void keep_racers_playing(MatchDelivery& delivery);

// A draw for what team `team`'s own worms do: under the rule from the team's
// generator, with the frame mixed in as the match's is; else, and for a team
// past the six, the match's own draw.
std::uint32_t draw_team_random(MatchState& match, std::uint32_t team);

// The race's finish, each frame of the manager's update under the
// race mode with a finish: each team's first living worm in it is noted with
// the frame; the first to reach it wins and every other team is out.
// Returns whether this frame decided the race.
bool finish_race(MatchState& match);

// Whether the manager's turn stays as it is whatever a team's worm does (a
// used weapon, its loss of control or its hurt, the end-turn key, or the turn's time). Not during placement.
[[nodiscard]] bool realtime_keeps_turn(const MatchState& match);

}  // namespace wh::sim
