// SPDX-License-Identifier: GPL-3.0-or-later
// How often each piece comes up on a Rooms map.
#include <styles/rooms_taste.hh>

#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

namespace wh::shopper_map_generator {

RoomsTaste pick_rooms_taste(math::RandomSource& random) {
    RoomsTaste taste;
    taste.thick = random.pick({12, 14, 16, 18, 20});
    taste.look = pick_weighted<WallLook>(
        random, {{WallLook::PLAIN, 4}, {WallLook::BEADS, 2}, {WallLook::ROUGH, 3}, {WallLook::MIXED, 3}});
    taste.plan = random.pick({RoomsPlan::GREAT_HALL, RoomsPlan::HALLS, RoomsPlan::MAZE, RoomsPlan::SHAFTS});
    taste.busy = random.between(550, BUSIEST);
    taste.slope_chance = random.pick({0U, 0U, 35U, 80U});
    taste.floor_pieces = varied<FloorPiece>(random,
                                            {{FloorPiece::BLOCK, 6},
                                             {FloorPiece::STEP, 3},
                                             {FloorPiece::TABLE, 4},
                                             {FloorPiece::POST, 2},
                                             {FloorPiece::RAMP, 3},
                                             {FloorPiece::CABIN, 2},
                                             {FloorPiece::NONE, 3}},
                                            FloorPiece::NONE);
    taste.ceiling_pieces = varied<CeilingPiece>(random,
                                                {{CeilingPiece::HANGER, 4},
                                                 {CeilingPiece::HOOK, 3},
                                                 {CeilingPiece::TEETH, 2},
                                                 {CeilingPiece::BLOCK, 2},
                                                 {CeilingPiece::NONE, 1}},
                                                CeilingPiece::NONE);
    taste.wall_pieces = varied<WallPiece>(
        random, {{WallPiece::GRIPS, 5}, {WallPiece::SHELF, 5}, {WallPiece::POCKET, 3}, {WallPiece::NONE, 2}},
        WallPiece::NONE);
    return taste;
}

}  // namespace wh::shopper_map_generator
