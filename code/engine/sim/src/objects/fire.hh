// SPDX-License-Identifier: GPL-3.0-or-later
// Fires (the effect, under the listener (0, 23)): a blob of
// burning napalm, petrol or oil. It falls with gravity and drifts with the
// wind, scorches the landscape it rests on, burns the worms and drums it
// touches, spreads into fires of a generation fewer, and goes out as its heat
// runs down or in the water.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/weapon_def.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// A fire from its twelve words, under
// the fires' listener, taking a place among the match's fires (the oldest
// goes out when they are full). Below logic version 52 a fire of no lifetime
// is an error the match shows instead; from it the lifetime is taken as 1. A
// fire's own spreading lights its fires inside fire.cc.
ObjectId construct_fire(MatchState& match, FireLaunch launch);

// A shot's fire fragments: one fire where it explodes, falling, of the
// shot's fragment words (`fragments` [2] / 2 generations, [3] spread time,
// [4] lifetime, [5] lasting); the camera's look is drawing.
void throw_fire_fragments(MatchState& match, math::Fixed x, math::Fixed y, const std::array<std::int32_t, 7>& fragments,
                          std::int32_t team);

// A bounce of a shot of sprite 64 throws twelve fires around (x, y), each
// placed by two draws from the match's generator, falling, for 5000 ms,
// spreading after 100 ms but no further.
void scatter_bounce_fires(MatchState& match, math::Fixed x, math::Fixed y, std::int32_t team);

// A Flame Thrower's flame, a fire from the worm's `launch` that burns for as
// long as its weapon says, spreads after its weapon's delay for its weapon's
// number of generations, and lasts by its weapon's rate. Its sound is drawing;
// WA.exe also marks it (inherited as it spreads), which only word 7 of message
// 75 carries and nothing reads.
void throw_flame(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch);

// Four fires thrown from (x, y) to the four diagonals at 8.0, spreading
// every 100 ms: an oil drum's (5000 ms, 15 generations) and an exploding
// crate's (3000 ms, 5 generations).
void throw_fires_to_corners(MatchState& match, math::Fixed x, math::Fixed y, std::int32_t lifetime_ms,
                            std::int32_t generations, std::int32_t team);

}  // namespace wh::sim
