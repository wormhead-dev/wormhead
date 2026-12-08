// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/terrain_undo.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstdint>

namespace wh::sim {

namespace {

// The header each saved rectangle starts with.
constexpr std::int32_t RECTANGLE_HEADER = 24;

// Adds `bytes`; whether they still fit.
bool add(TerrainUndo& undo, std::int32_t bytes) {
    undo.used = math::wrapping_add(undo.used, bytes);

    if (undo.used > TerrainUndo::CAPACITY) {
        undo.full = true;
        return false;
    }

    return true;
}

}  // namespace

void save_terrain_undo(MatchState& match, std::int32_t left, std::int32_t top, std::int32_t right,
                       std::int32_t bottom) {
    TerrainUndo& undo = match.terrain_undo;
    if (!undo.armed || undo.full) {
        return;
    }

    left = std::max(left, 0);
    top = std::max(top, 0);
    right = std::min(right, match.setup.map_width);
    bottom = std::min(bottom, match.setup.map_height);

    if (left >= right || top >= bottom) {
        return;
    }

    const std::int32_t rows = bottom - top;
    // A mask row: the bytes from the one holding the left edge to the one
    // holding the right, 8 pixels a byte.
    const std::int32_t mask_row = ((right + 7) & ~7) - (left & ~7);
    const std::int32_t mask_bytes = math::wrapping_mul(mask_row >> 3, rows);
    static_cast<void>(add(undo, RECTANGLE_HEADER) && add(undo, math::wrapping_mul(right - left, rows)) &&
                      add(undo, mask_bytes) && add(undo, mask_bytes));
}

}  // namespace wh::sim
