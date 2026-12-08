// SPDX-License-Identifier: GPL-3.0-or-later
// Gravestones: what a dead worm leaves where it died.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>

#include <cstdint>

namespace wh::sim {

// The object with its constructor: a gravestone of `team` at (x,
// y), the last of the team's objects. It takes a handle, collides with the
// landscape and the water, and starts upwards at 2 pixels a frame; when
// something is in the way at (x, y) it is left above the map and falls in.
// `facing` (the worm's, -1 or 1) flips its sprite. Returns no_object when
// the team is gone.
ObjectId spawn_gravestone(MatchDelivery& delivery, std::int32_t team, math::Fixed x, math::Fixed y,
                          std::int32_t facing);

}  // namespace wh::sim
