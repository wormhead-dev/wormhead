// SPDX-License-Identifier: GPL-3.0-or-later
// The land generator's worm spawn points and their sort, on the
// generator's state. Private to wh-assets.
#pragma once

#include <landgen/generator.hh>

#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/land.hh>

#include <cstdint>
#include <expected>
#include <vector>

namespace wh::assets::landgen {

enum class SpawnSearchError : std::uint8_t {
    OUTSIDE_MASK,     // the surface search reads past the collision mask
    GRASS_MISSING,    // a girder point needs grass.img's pixel (128, 0)
    GIRDER_MISSING,   // a girder point needs bridge.img
};

// From the generator's random state:
//   1. surface points, at most `limit`: columns stepped by width / 70, each
//      searched from half the water line down to 60 rows above it, then up
//      to row 20, for a collision pixel at (x + 20, y + 60) with no grid
//      cell set under the 48 x 48 area at (x, y); each found point is
//      (x + 20, y + 20) and reserves the cells under the 108 x 108 area at
//      (x - 30, y - 30);
//   2. when that found fewer than both `limit` and `quota`, girder points up
//      to `quota`: random spots at least 130 pixels from every point so far,
//      carved out of the land with a ring in the girder colour and a girder
//      below;
//   3. sorted by x the way WA.exe's bubble pass sorts them.
// The art, both masks and the cell grid change as WA.exe changes them.
[[nodiscard]] std::expected<std::vector<LandPoint>, SpawnSearchError> place_spawn_points(Generator& generator,
                                                                                         std::int32_t quota,
                                                                                         std::int32_t limit);

// The build's failure for a spawn search error.
[[nodiscard]] LandBuildFailure spawn_failure(SpawnSearchError error);

}  // namespace wh::assets::landgen
