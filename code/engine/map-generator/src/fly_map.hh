// SPDX-License-Identifier: GPL-3.0-or-later
// The Fly type: a tall pillar in the middle under an open sky. The roof only
// reaches in from the two corners.
#pragma once

#include <mask.hh>
#include <random_source.hh>

namespace wh::map_generator {

[[nodiscard]] Mask draw_fly_map(RandomSource random);

}  // namespace wh::map_generator
