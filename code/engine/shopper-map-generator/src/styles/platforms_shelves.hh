// SPDX-License-Identifier: GPL-3.0-or-later
// The shelves of a Platforms map: those on its levels, those that grow from
// its walls, and the posts that hold some of them up.
#pragma once

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_taste.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

class PlatformsShelves {
public:
    // Everything it is given outlives it.
    PlatformsShelves(math::RandomSource& random, PlatformsLand& land, const PlatformsTaste& taste)
        : random_(random)
        , land_(land)
        , canvas_(land.canvas())
        , taste_(taste) {}

    void fill_levels();
    void grow_from_walls();
    // Some shelves stand on a post or hang from the one above.
    void hold_up();

private:
    enum class WallPiece : std::uint8_t {
        NONE,
        SHELF,
        BLOCK,
        BOX
    };

    // A shelf being drawn, and the parts of it left for fittings.
    struct Shelf {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t length = 0;
        Stretch top;
        Stretch underside;
    };

    // One shelf with its top at y, if there is room. It keeps a worm's way
    // round it, except at the walls.
    [[nodiscard]] bool add(ShelfKind kind, std::int32_t x, std::int32_t y, std::int32_t length);
    [[nodiscard]] bool has_room(ShelfKind kind, const Shelf& shelf) const;
    void shape(ShelfKind kind, Shelf& shelf);
    void shape_stairs(Shelf& shelf);
    // One end of the shelf bends up or down and goes on level.
    void shape_slope(Shelf& shelf);
    void shape_clump(Shelf& shelf);
    void shape_room(Shelf& shelf);
    void draw_wall_piece(WallPiece piece, std::int32_t side, std::int32_t wall, const Surface& at, std::int32_t tall);

    math::RandomSource& random_;
    PlatformsLand& land_;
    Canvas& canvas_;
    const PlatformsTaste& taste_;
};

}  // namespace wh::shopper_map_generator
