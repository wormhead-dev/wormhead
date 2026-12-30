// SPDX-License-Identifier: GPL-3.0-or-later
// The City style: buildings on the ground of a closed box, with streets
// between them and a few things to rope from in the air above.
#pragma once

#include <mask.hh>
#include <random_source.hh>

namespace wh::map_generator {

[[nodiscard]] Mask draw_city_map(RandomSource random);

}  // namespace wh::map_generator
