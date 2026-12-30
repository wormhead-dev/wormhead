// SPDX-License-Identifier: GPL-3.0-or-later
// Puts a Rooms map together: the frame, the walls, then what stands and hangs
// on them. The numbers are the spread of the frame's openings, in pixels.
#include <styles/rooms_map.hh>

#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <drawing/openings.hh>
#include <styles/rooms_fittings.hh>
#include <styles/rooms_grid.hh>
#include <styles/rooms_island.hh>
#include <styles/rooms_taste.hh>
#include <styles/rooms_walls.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

namespace {

void draw_frame(math::RandomSource& random, Canvas& canvas, std::int32_t thick) {
    canvas.rect(0, 0, MAP_WIDTH, thick);
    canvas.rect(0, MAP_HEIGHT - thick, MAP_WIDTH, MAP_HEIGHT);
    canvas.rect(0, 0, thick, MAP_HEIGHT);
    canvas.rect(MAP_WIDTH - thick, 0, MAP_WIDTH, MAP_HEIGHT);
    const std::int32_t roof_gaps = random.pick({0, 0, 1, 2});

    for (const Stretch& gap : gaps_in(random, {0, MAP_WIDTH}, {roof_gaps, 46, 110, 200})) {
        canvas.rect(gap.from, 0, gap.to, thick, Paint::AIR);
    }

    for (const std::int32_t x : {0, MAP_WIDTH - thick}) {
        const std::int32_t wall_gaps = random.pick({0, 1, 1});

        for (const Stretch& gap : gaps_in(random, {80, MAP_HEIGHT - 60}, {wall_gaps, 40, 70, 60})) {
            canvas.rect(x, gap.from, x + thick, gap.to, Paint::AIR);
        }
    }
}

}  // namespace

Mask draw_rooms_map(math::RandomSource random) {
    const RoomsTaste taste = pick_rooms_taste(random);
    Canvas canvas;
    draw_frame(random, canvas, taste.thick);
    RoomsGrid grid(random, taste.thick);
    RoomsWalls walls(random, canvas, grid, taste);
    walls.build();
    RoomsIsland(random, canvas, grid, walls.thick()).add();
    RoomsFittings(random, canvas, grid, walls, taste).furnish();
    return canvas.land();
}

}  // namespace wh::shopper_map_generator
