// SPDX-License-Identifier: GPL-3.0-or-later
// The small things of a Platforms map: what stands on its shelves and hangs
// under them, and loose tiles in the open.
#pragma once

#include <drawing/canvas.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_taste.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

class PlatformsFittings {
public:
    // Everything it is given outlives it.
    PlatformsFittings(math::RandomSource& random, PlatformsLand& land, const PlatformsTaste& taste)
        : random_(random)
        , land_(land)
        , canvas_(land.canvas())
        , taste_(taste) {}

    void furnish();
    // Rows of loose tiles in the open, as platform games have them.
    void add_tile_rows();

private:
    // Each returns the width it took, 0 when there was no room.
    [[nodiscard]] std::int32_t stand(TopPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit);
    [[nodiscard]] std::int32_t hang(UnderPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit);

    math::RandomSource& random_;
    PlatformsLand& land_;
    Canvas& canvas_;
    const PlatformsTaste& taste_;
};

}  // namespace wh::shopper_map_generator
