// SPDX-License-Identifier: GPL-3.0-or-later
// The Rooms style: thin walls that grow from the frame and from each other
// along an uneven grid, round one large open room.
#pragma once

#include <drawing/mask.hh>

#include <wh/math/random_source.hh>

namespace wh::map_generator {

[[nodiscard]] Mask draw_rooms_map(math::RandomSource random);

}  // namespace wh::map_generator
