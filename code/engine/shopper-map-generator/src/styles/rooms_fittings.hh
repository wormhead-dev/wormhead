// SPDX-License-Identifier: GPL-3.0-or-later
// The small things of a Rooms map: what stands on its floors, hangs under them
// and sticks out of its walls, and the holes in its lowest floor.
#pragma once

#include <drawing/canvas.hh>
#include <styles/rooms_grid.hh>
#include <styles/rooms_taste.hh>
#include <styles/rooms_walls.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

class RoomsFittings {
public:
    // Everything it is given outlives it.
    RoomsFittings(math::RandomSource& random, Canvas& canvas, const RoomsGrid& grid, const RoomsWalls& walls,
                  const RoomsTaste& taste)
        : random_(random)
        , canvas_(canvas)
        , grid_(grid)
        , walls_(walls)
        , taste_(taste) {}

    void furnish();

private:
    void cut_floor_holes();
    void furnish_floor(std::int32_t y, std::int32_t from, std::int32_t to);
    void draw_floor_piece(FloorPiece piece, const Box& box);
    void draw_step(const Box& box);
    void draw_cabin(const Box& box);
    void furnish_ceiling(std::int32_t y, std::int32_t from, std::int32_t to);
    void draw_ceiling_piece(CeilingPiece piece, const Box& box);
    void draw_hanger(const Box& box);
    void draw_hook(const Box& box);
    void furnish_wall(std::int32_t x, std::int32_t side, std::int32_t from, std::int32_t to);

    // A gap of about the size, wider on maps with less on their walls.
    [[nodiscard]] std::int32_t gap(std::int32_t low, std::int32_t high) {
        return random_.between(low, high) * BUSIEST / taste_.busy;
    }

    math::RandomSource& random_;
    Canvas& canvas_;
    const RoomsGrid& grid_;
    const RoomsWalls& walls_;
    const RoomsTaste& taste_;
};

}  // namespace wh::shopper_map_generator
