// SPDX-License-Identifier: GPL-3.0-or-later
// The objects' own random numbers in an online match that waits between its
// rounds (wh/sim/state/round_gate.hh). There each player records their turn
// apart, and all of the turns are then played together. With the one generator
// the game draws from, another team's worm that scratches its head would change
// where a machine gun's next bullet goes, and the play-out would not show what
// the player saw. So once a round opens every object, be it a worm, a
// projectile, a mine or the manager, draws from numbers of its own: what one
// does never changes another's luck. A new object's numbers come from those of
// the object that made it.
//
// Every other match draws from the match's own generators (match/draws.hh).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/stage/object_id.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::sim {

// A round opens: every object gets its numbers, all of them from one draw of
// the match's generator.
void give_objects_random(MatchState& match);

// A new object, last among `owner`'s children.
ObjectId add_object(MatchState& match, ObjectId owner, Kind kind);

// While `team`'s rain or crate shower goes on, the manager draws from the
// team's own numbers: nobody else's round changes where it falls.
[[nodiscard]] ObjectId object_of_team(const MatchState& match, std::int32_t team);

// The objects' numbers in the stream's order of the objects, for a saved
// state: none for a match that doesn't wait between rounds.
using ObjectRandom = std::vector<std::optional<std::uint32_t>>;

[[nodiscard]] ObjectRandom snapshot_object_random(const MatchState& match);
void restore_object_random(MatchState& match, std::span<const std::optional<std::uint32_t>> saved);
[[nodiscard]] std::uint32_t object_random_checksum(std::span<const std::optional<std::uint32_t>> saved);

}  // namespace wh::sim
