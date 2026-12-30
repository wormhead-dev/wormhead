// SPDX-License-Identifier: GPL-3.0-or-later
// One attempt at a Shopper map, before it is measured.
#pragma once

#include <drawing/mask.hh>

#include <wh/shopper_map_generator/shopper_map.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

// The seed is the attempt's own, not the map's.
[[nodiscard]] Mask draw_shopper_map(ShopperStyle style, std::uint64_t seed);

}  // namespace wh::shopper_map_generator
