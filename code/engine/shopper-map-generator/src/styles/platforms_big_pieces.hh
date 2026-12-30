// SPDX-License-Identifier: GPL-3.0-or-later
// The big pieces of a Platforms map, which go in before the shelves: blocks,
// towers, airships and the like.
#pragma once

#include <drawing/canvas.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_taste.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

class PlatformsBigPieces {
public:
    // Everything it is given outlives it.
    PlatformsBigPieces(math::RandomSource& random, PlatformsLand& land, const PlatformsTaste& taste)
        : random_(random)
        , land_(land)
        , canvas_(land.canvas())
        , taste_(taste) {}

    // Four to six of them, as far as there is room.
    void add_all();

private:
    // Each returns whether there was room for it.
    [[nodiscard]] bool add(BigPiece piece);
    [[nodiscard]] bool add_slab();
    [[nodiscard]] bool add_ramp();
    [[nodiscard]] bool add_pyramid();
    [[nodiscard]] bool add_hill();
    [[nodiscard]] bool add_tower();
    [[nodiscard]] bool add_tree();
    [[nodiscard]] bool add_hull();
    [[nodiscard]] bool add_keep();
    [[nodiscard]] bool add_machine();

    math::RandomSource& random_;
    PlatformsLand& land_;
    Canvas& canvas_;
    const PlatformsTaste& taste_;
};

}  // namespace wh::shopper_map_generator
