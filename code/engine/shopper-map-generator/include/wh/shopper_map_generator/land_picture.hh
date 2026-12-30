// SPDX-License-Identifier: GPL-3.0-or-later
// The land of a generated map: where there is ground and where there is air,
// without colours. It has the size and the layout of the picture a drawn map
// carries, so a game theme can be laid over it.
#pragma once

#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

struct LandPicture {
    static constexpr std::uint16_t WIDTH = 1920;
    static constexpr std::uint16_t HEIGHT = 696;

    std::vector<std::uint8_t> pixels;  // WIDTH * HEIGHT, top row first, 1 for land
};

}  // namespace wh::shopper_map_generator
