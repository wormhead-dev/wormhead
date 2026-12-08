// SPDX-License-Identifier: GPL-3.0-or-later
// What the producers ask of the match, read the way WA.exe reads it.
#pragma once

#include <wh/controls/commands/cursor.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/team.hh>

#include <cstdint>

namespace wh::controls {

// The match's worm record of a team's worm, both from 1; nothing for numbers
// outside the records.
[[nodiscard]] const sim::WormRecord* worm_record(const sim::MatchState& match, std::int32_t team, std::int32_t worm);

// The live worm registered under (16 * team + worm, 2), the newest when several
// are.
[[nodiscard]] const sim::Worm* find_worm(const sim::MatchState& match, std::int32_t team, std::int32_t worm);
// The same worm's id; no_object when there is none.
[[nodiscard]] sim::ObjectId find_worm_id(const sim::MatchState& match, std::int32_t team, std::int32_t worm);

// The camera's target kept in view as the cursor's moves ask it: with the
// Girder or the Bridge kit in hand (the team's weapon 34 or 36), the cursor
// kept where its picture fits. False when the match has no picture of the
// team's target handle.
[[nodiscard]] bool keep_girder_in_view(const sim::MatchState& match, const sim::Team& team, Cursor& cursor);

// A team's alliance: the roster builder writes team k's group into record k +
// 1, and the sixth team's into the dword after the records.
[[nodiscard]] std::int32_t alliance_of(const sim::MatchState& match, std::int32_t team);

// A team of `player` in `alliance`, in the roster.
[[nodiscard]] bool player_in_alliance(const sim::MatchState& match, std::int32_t player, std::int32_t alliance);

// More than one of the team's worms lives.
[[nodiscard]] bool has_two_living_worms(const sim::MatchState& match, std::int32_t team);

// How many of a weapon the team can use now, 0 while its delay holds it back
// and for the Select Worm with one worm left.
[[nodiscard]] std::int32_t available_ammo(const sim::MatchState& match, std::int32_t team, sim::Weapon weapon);

}  // namespace wh::controls
