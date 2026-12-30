// SPDX-License-Identifier: GPL-3.0-or-later
// The Fly type: a tall pillar in the middle under an open sky. The roof only
// reaches in from the two corners.
#pragma once

#include <drawing/mask.hh>

#include <wh/math/random_source.hh>

namespace wh::shopper_map_generator {

[[nodiscard]] Mask draw_fly_map(math::RandomSource random);

}  // namespace wh::shopper_map_generator
