// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a map in its style and fills what no worm could leave.
#include <shopper_draw.hh>

#include <drawing/mask.hh>
#include <measures/land_regions.hh>
#include <styles/city_map.hh>
#include <styles/fly_map.hh>
#include <styles/platforms_map.hh>
#include <styles/rooms_map.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

namespace {

// The layout's own seed, of those derived from an attempt's.
constexpr std::uint64_t LAYOUT_PURPOSE = 1;

Mask draw_style(ShopperStyle style, math::RandomSource random) {
    switch (style) {
    case ShopperStyle::CITY:
        return draw_city_map(random);
    case ShopperStyle::ROOMS:
        return draw_rooms_map(random);
    case ShopperStyle::PLATFORMS:
        return draw_platforms_map(random);
    default:  // ShopperStyle::FLY
        break;
    }

    return draw_fly_map(random);
}

}  // namespace

Mask draw_shopper_map(ShopperStyle style, std::uint64_t seed) {
    return fill_pockets(draw_style(style, math::RandomSource(math::RandomSource::derive(seed, LAYOUT_PURPOSE))));
}

}  // namespace wh::shopper_map_generator
