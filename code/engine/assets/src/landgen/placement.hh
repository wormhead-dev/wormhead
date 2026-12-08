// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's bridges and theme objects, each placed on the 8 x 8
// cell grid by random tries, with the steps they are made of. Private to
// wh-assets.
#pragma once

#include <landgen/generator.hh>

#include <wh/assets/maps/level_objects.hh>
#include <wh/assets/pictures/image.hh>

#include <cstdint>

namespace wh::assets::landgen {

// The blit modes the placing passes use: 1 over the destination, 3 only
// into its empty pixels.
enum class Blit : std::uint8_t {
    OVER = 1,
    BEHIND = 3,
};

void blit(Image& destination, std::int32_t x, std::int32_t y, const Image& source, Blit mode);

// ---- bridges

// No cell set in the 8 columns from `column`, 3 rows above and below `row`.
[[nodiscard]] bool block_clear(const Generator& generator, std::int32_t column, std::int32_t row);

// A ledge (solid cells 3, 4 and 5 rows under `row`) at `column` on the map,
// then pieces of 8 cells of clear air until a ledge 15 cells past the last
// piece; only 4 and more pieces count. `pieces` is left at the count it
// reached.
[[nodiscard]] bool bridge_fits(const Generator& generator, std::int32_t column, std::int32_t row, std::int32_t& pieces);

// The arch of air under the bridge: column i of its pieces * 8, starting 8
// cells in, clear for min(i, length - i) rows from `row`.
[[nodiscard]] bool span_clear(const Generator& generator, std::int32_t column, std::int32_t row, std::int32_t pieces);

// The left end at the cell's pixel, a middle piece every 64 pixels, the
// right end after them, each behind the art and over the collision mask; 6
// rows of pieces * 8 + 16 cells reserved.
void paste_bridge(Generator& generator, std::int32_t column, std::int32_t row, std::int32_t pieces);

// From `column` in steps of `step` while on the map, the first place a
// bridge fits, pasted.
bool try_bridge(Generator& generator, std::int32_t column, std::int32_t row, std::int32_t step);

// The grid classified, then `count` bridges, each given 16 tries at a
// random cell, walking left and then right from it.
void place_bridges(Generator& generator, std::int32_t count);

// ---- objects

// Every cell under the object neither reserved nor under an object, and
// empty or solid where its fit grid says.
[[nodiscard]] bool object_fits(const Generator& generator, const LevelObject& object, std::int32_t column,
                               std::int32_t row);

// The picture into the art (behind or over), the masks it stamps, the cells
// reserved or classified, and bit 7 set over its partly covered cells.
void paste_object(Generator& generator, const LevelObject& object, std::int32_t column, std::int32_t row);

// One cell at a time toward `direction` while on the map, until it fits.
bool slide_and_place(Generator& generator, const LevelObject& object, std::int32_t column, std::int32_t row,
                     ObjectAnchor direction);

// `count` objects, each picked by weight, given 16 tries at a random cell,
// slid toward its anchor and then the other way. Nothing when the theme has
// no objects. The weights must pass check_object_placement.
void place_objects(Generator& generator, std::int32_t count);

}  // namespace wh::assets::landgen
