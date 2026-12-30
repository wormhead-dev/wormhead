// SPDX-License-Identifier: GPL-3.0-or-later
// Whether a map is within what real maps of its style are like.
#pragma once

#include <measures/land_measures.hh>

#include <wh/shopper_map_generator/shopper_map.hh>

namespace wh::shopper_map_generator {

// Also no when more than a few crates would land in shut-in places, with the
// indestructible border or without it.
[[nodiscard]] bool keeps_style_bounds(const LandMeasures& measures, ShopperStyle style);

}  // namespace wh::shopper_map_generator
