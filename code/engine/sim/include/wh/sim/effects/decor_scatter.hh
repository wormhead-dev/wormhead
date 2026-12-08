// SPDX-License-Identifier: GPL-3.0-or-later
// Where the landscape decor starts: the background sprites the match setup
// scatters over a map without a border.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/state/decor.hh>

#include <cstdint>
#include <vector>

namespace wh::sim {

// The landscape's decor with the decor's construction: the decor's
// blocks in the order they are built, 32 of them (10 on a bordered map,
// where the setup never scatters them). The positions come from a generator
// of its own seeded 0x12345678, so the layout depends only on the map: x
// across [map_left, map_right), y a sixteenth of the map's height down, less
// 256 pixels without a border, and lower by up to a tenth of the height
// sprite by sprite; a drift of 0.5 to 1.5 pixels a frame either way; and
// three sprites, a third of the decor each. map_right must lie a pixel or
// more right of map_left (WA.exe divides by the width).
[[nodiscard]] std::vector<DecorBlock> scatter_decor(math::Fixed map_left, math::Fixed map_right,
                                                    std::int32_t map_height, bool has_border);

}  // namespace wh::sim
