// SPDX-License-Identifier: GPL-3.0-or-later
// The team and worm records in the match data, and what WA.exe asks of them.
#pragma once

#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/round_gate.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// Teams and worms are numbered from 1.
[[nodiscard]] TeamRecord& team_record(MatchState& match, std::uint32_t team);
[[nodiscard]] WormRecord& worm_record(MatchState& match, std::uint32_t team, std::uint32_t worm);

// The dword at `field` of worm `worm`'s record in team `team`'s, where the game
// finds it from the two numbers with no check: a worm outside 1..8, such as a
// team's worm 0 before any is chosen, reads the records before it, or the bags
// before the first team's. A dword outside the bags and the team records is
// reported, and read as 0.
[[nodiscard]] std::uint32_t worm_record_word(MatchState& match, std::uint32_t team, std::int32_t worm,
                                             std::size_t field);

// A team's alliance. The roster builder writes team k's group into record k +
// 1, so team t's is in record t, and the sixth team's in the dword after the
// records.
[[nodiscard]] std::int32_t alliance_of(const MatchState& match, std::uint32_t team);

// The counts to spend or add to, including the team's own pickups.
[[nodiscard]] WeaponCounts& weapon_counts(MatchState& match, std::uint32_t team);

// The inventory of a team's alliance (by alliance).
[[nodiscard]] const AllianceInventory& inventory_of(const MatchState& match, std::uint32_t team);
[[nodiscard]] AllianceInventory& inventory_of(MatchState& match, std::uint32_t team);

// Whether a team has more than one worm with health left.
[[nodiscard]] bool has_two_living_worms(const MatchState& match, std::uint32_t team);

// How many of a weapon a team can use now: its count, or 0 while
// the weapon's delay holds it back, and 0 for the Select Worm when the team
// has a single worm left.
[[nodiscard]] std::int32_t available_ammo(const MatchState& match, std::uint32_t team, Weapon weapon);

// The team's worm in play, 0 for none, with the
// engine's counts of the teams that have one.
void set_active_worm(MatchState& match, std::uint32_t team, std::uint32_t worm);

}  // namespace wh::sim
