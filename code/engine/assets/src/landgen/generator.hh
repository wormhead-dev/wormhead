// SPDX-License-Identifier: GPL-3.0-or-later
// The land generator's working state (WA.exe keeps it in one block, filled
// as the generator runs) and the passes over it every style runs: the cell
// grid and the masks from the art. Private to wh-assets.
#pragma once

#include <wh/assets/maps/level_objects.hh>
#include <wh/assets/pictures/image.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::assets::landgen {

// What an 8 x 8 cell of the grid holds. Bit 7 is set over an object's
// partly covered cells; a reserved cell refuses every object.
enum class Cell : std::uint8_t {
    EMPTY = 0,
    PARTIAL = 1,
    SOLID = 2,
    RESERVED = 3,  // a spawn point's surroundings, an object or a bridge
};

inline constexpr std::uint8_t CELL_UNDER_OBJECT = 0x80;

// A point of the outline, 16.16.
struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(Point, Point) = default;
};

struct Generator {
    std::int32_t cavern = 0;
    std::int32_t water_percent = 0;
    std::vector<Point> outline;
    std::uint32_t random = 0;
    std::int32_t width = 0;          // the art's
    std::int32_t height = 0;
    Image art;                       // 8-bit registry indices
    Image collision;                 // 1-bit, land.dat's second picture
    Image display;                   // 1-bit, land.dat's third picture
    Image cells;                     // 8-bit, one Cell per 8 x 8 art cell
    const Image* texture = nullptr;  // text.img
    const Image* grass = nullptr;    // grass.img; pixel (128, 0) is the girder colour
    const Image* bridge_left = nullptr;   // bridge-l.img
    const Image* bridge = nullptr;        // bridge.img, also the girder
    const Image* bridge_right = nullptr;  // bridge-r.img
    std::int32_t style = 0;
    std::span<const LevelObject> objects;
    // The subdivision's complexity, its range at the segment's length, and
    // its two random scales, all 16.16.
    std::array<std::int32_t, 4> complexity{};
};

// The generator's LCG (times 0x19660D, plus 0x3C6EF35F): the new state.
std::uint32_t advance_random(Generator& generator);

// Cells [column_begin, column_end) x [row_begin, row_end) of the grid from
// the art: EMPTY with no pixel set, SOLID with all 64, else PARTIAL.
void classify_cells(Generator& generator, std::int32_t row_begin, std::int32_t column_begin, std::int32_t column_end,
                    std::int32_t row_end);

// Each row's first width / 8 * 8 art pixels into `mask`, a bit set where
// the pixel is not 0.
void build_mask_from_art(const Generator& generator, Image& mask);

}  // namespace wh::assets::landgen
