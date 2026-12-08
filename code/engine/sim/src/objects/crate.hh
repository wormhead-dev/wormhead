// SPDX-License-Identifier: GPL-3.0-or-later
// Crates: they fall after a turn on a parachute, a worm that
// touches one takes what is in it, and an explosion or a strike sets one
// off.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/crate.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/weapon_def.hh>

#include <cstdint>

namespace wh::sim {

// How a new crate comes in (a crate's construction's last argument).
enum class CrateEntry : std::int32_t {
    PLACED = 0,     // set on the ground where it is
    DROPPED = 1,    // falls, its parachute opening later
    PARACHUTE = 2,  // falls on its open parachute
};

// A crate of `contents` under the launcher, at
// the contents' drop point or, inside the landscape there, 16 pixels at
// a time higher. Returns no_object without a launcher.
ObjectId spawn_crate(MatchDelivery& delivery, const CrateContents& contents, CrateEntry entry);

// Hidden contents are drawn now, from the crate's choices by
// weight or from the crate bag.
void reveal_contents(Crate& crate, MatchState& match);

// The crate goes; its handle goes back and it no longer counts
// against the scheme's limit.
void remove_crate(MatchDelivery& delivery, ObjectId crate_id);

// The kind of crate a weapon goes in: the utilities, 62 to 70, in a
// UTILITY crate, the others in a WEAPON crate.
[[nodiscard]] CrateKind crate_kind_of(Weapon weapon);

// The sheep a crate lets loose and whose drop
// weight the scheme's option bit 2 raises: the Sheep, the Super and Aqua
// Sheep, the Sheep Strike, and by the rules the Sheep Launcher.
[[nodiscard]] bool drop_weight_kind(Weapon weapon, Rules rules);

}  // namespace wh::sim
