// SPDX-License-Identifier: GPL-3.0-or-later
// Where a map's frame is open: gaps in the roof and the walls, and holes in
// the floor.
#pragma once

#include <wh/math/random_source.hh>

#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

struct Stretch {
    std::int32_t from = 0;
    std::int32_t to = 0;

    friend bool operator==(const Stretch&, const Stretch&) = default;
};

struct GapSizes {
    std::int32_t count = 0;
    std::int32_t narrowest = 0;
    std::int32_t widest = 0;
    std::int32_t margin = 0;  // kept between two gaps, and to the line's ends
};

// Up to `count` gaps in a line, in order. There are fewer when they do not fit.
[[nodiscard]] std::vector<Stretch> gaps_in(math::RandomSource& random, Stretch line, const GapSizes& sizes);

// A floor hole's width. Most let a worm through but not a crate.
[[nodiscard]] std::int32_t floor_hole_width(math::RandomSource& random);

}  // namespace wh::shopper_map_generator
