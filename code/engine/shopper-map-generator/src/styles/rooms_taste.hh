// SPDX-License-Identifier: GPL-3.0-or-later
// What a Rooms map favours: how its walls look and run, and what stands and
// hangs on them.
#pragma once

#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

enum class RoomsPlan : std::uint8_t {
    GREAT_HALL,  // a long wall round the open room
    HALLS,       // long level walls
    MAZE,        // short walls all over
    SHAFTS,      // long upright walls
};

enum class WallLook : std::uint8_t {
    PLAIN,
    BEADS,
    ROUGH,
    MIXED
};
enum class FloorPiece : std::uint8_t {
    NONE,
    BLOCK,
    STEP,
    TABLE,
    POST,
    RAMP,
    CABIN
};
enum class CeilingPiece : std::uint8_t {
    NONE,
    HANGER,
    HOOK,
    TEETH,
    BLOCK
};
enum class WallPiece : std::uint8_t {
    NONE,
    GRIPS,
    SHELF,
    POCKET
};

// As much on the walls as any map has.
inline constexpr std::int32_t BUSIEST = 1000;

struct RoomsTaste {
    std::int32_t thick = 0;  // of the frame, and of the walls that are not mixed
    WallLook look = WallLook::PLAIN;
    RoomsPlan plan = RoomsPlan::GREAT_HALL;
    std::int32_t busy = 0;           // how much there is on the walls, up to BUSIEST
    std::uint32_t slope_chance = 0;  // of filling a wall's corner with a slope
    WeightedTable<FloorPiece> floor_pieces;
    WeightedTable<CeilingPiece> ceiling_pieces;
    WeightedTable<WallPiece> wall_pieces;
};

[[nodiscard]] RoomsTaste pick_rooms_taste(math::RandomSource& random);

}  // namespace wh::shopper_map_generator
