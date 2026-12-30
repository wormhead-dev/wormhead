// SPDX-License-Identifier: GPL-3.0-or-later
// What a Platforms map favours. Each gets one theme, whose own weights are
// varied, so that two maps of a theme differ too.
#pragma once

#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

enum class BigPiece : std::uint8_t {
    CROOK,    // a thick walk with one or two bends
    SLAB,     // a heavy block with a stepped skyline and rooms in it
    PYRAMID,  // stairs up from the ground
    HULL,     // an airship
    HILL,     // a block on the ground
    TOWER,    // a column with shelves on both sides
    TREE,
    RAMP,     // a slanting girder between two flat ends
    MACHINE,  // a box with an arm, on one leg or hanger
    KEEP,     // a castle block with a room inside
};

enum class ShelfKind : std::uint8_t {
    FLAT,
    STAIRS,
    CLUMP,
    ROOM,
    TEETH,
    BELT,
    SLOPE
};
enum class TopPiece : std::uint8_t {
    PIPE,
    BLOCK,
    BUSH,
    POST,
    STACK,
    TABLE,
    HUT
};
enum class UnderPiece : std::uint8_t {
    NONE,
    LUMP,
    LAMP,
    SPIKES,
    BAR
};

struct PlatformsTaste {
    WeightedTable<BigPiece> big_pieces;
    WeightedTable<ShelfKind> shelves;
    WeightedTable<TopPiece> tops;
    WeightedTable<UnderPiece> unders;
    std::int32_t tile_rows = 0;  // how many rows of loose tiles
    std::int32_t thick = 0;      // of a shelf
    bool capped = false;         // shelves end in a slightly thicker cap
};

[[nodiscard]] PlatformsTaste pick_platforms_taste(math::RandomSource& random);

}  // namespace wh::shopper_map_generator
