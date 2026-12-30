// SPDX-License-Identifier: GPL-3.0-or-later
// The Platforms style: long shelves on several levels, with a few big pieces
// between them, after the maps that borrow from old platform games.
#pragma once

#include <drawing/mask.hh>

#include <wh/math/random_source.hh>

namespace wh::shopper_map_generator {

[[nodiscard]] Mask draw_platforms_map(math::RandomSource random);

}  // namespace wh::shopper_map_generator
