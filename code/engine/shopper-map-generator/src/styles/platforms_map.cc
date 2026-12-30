// SPDX-License-Identifier: GPL-3.0-or-later
// Puts a Platforms map together: the big pieces go in first, then the shelves
// fill the levels between them, then things are stood on every shelf and hung
// under it.
#include <styles/platforms_map.hh>

#include <drawing/mask.hh>
#include <styles/platforms_big_pieces.hh>
#include <styles/platforms_fittings.hh>
#include <styles/platforms_land.hh>
#include <styles/platforms_shelves.hh>
#include <styles/platforms_taste.hh>

#include <wh/math/random_source.hh>

#include <optional>

namespace wh::shopper_map_generator {

Mask draw_platforms_map(math::RandomSource random) {
    const PlatformsTaste taste = pick_platforms_taste(random);
    PlatformsLand land(random);
    PlatformsBigPieces(random, land, taste).add_all();
    PlatformsShelves shelves(random, land, taste);
    shelves.fill_levels();
    shelves.grow_from_walls();
    shelves.hold_up();
    land.canvas().keep_open(std::nullopt);  // small things may stand in the open air
    PlatformsFittings fittings(random, land, taste);
    fittings.furnish();
    fittings.add_tile_rows();
    return land.canvas().land();
}

}  // namespace wh::shopper_map_generator
