// SPDX-License-Identifier: GPL-3.0-or-later
// The City style: buildings on the ground of a closed box, with streets
// between them and a few things to rope from in the air above.
#pragma once

#include <drawing/mask.hh>

#include <wh/math/random_source.hh>

namespace wh::shopper_map_generator {

[[nodiscard]] Mask draw_city_map(math::RandomSource random);

}  // namespace wh::shopper_map_generator
