// SPDX-License-Identifier: GPL-3.0-or-later
// Something small and open standing free in a Rooms map's large room, as the
// best-known maps have.
#pragma once

#include <drawing/canvas.hh>
#include <styles/rooms_grid.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstdint>

namespace wh::shopper_map_generator {

class RoomsIsland {
public:
    // Everything it is given outlives it. `thick` is the last wall's.
    RoomsIsland(math::RandomSource& random, Canvas& canvas, const RoomsGrid& grid, std::int32_t thick)
        : random_(random)
        , canvas_(canvas)
        , grid_(grid)
        , thick_(std::max(10, thick - 4)) {}

    // Some maps have none.
    void add();

private:
    enum class Kind : std::uint8_t {
        NONE,
        ROOM,
        CROSS,
        PAIR,
        RING,
        STAIRS,
        BAR
    };

    void draw(Kind kind, const Box& box);
    void draw_room(const Box& box, bool ring);

    math::RandomSource& random_;
    Canvas& canvas_;
    const RoomsGrid& grid_;
    std::int32_t thick_;
};

}  // namespace wh::shopper_map_generator
