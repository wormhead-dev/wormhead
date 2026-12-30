// SPDX-License-Identifier: GPL-3.0-or-later
// Which lands keep a style's bounds.
#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <measures/land_measures.hh>
#include <measures/style_bounds.hh>
#include <shopper_draw.hh>

#include <wh/math/random_source.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using wh::math::RandomSource;
using wh::shopper_map_generator::Canvas;
using wh::shopper_map_generator::draw_shopper_map;
using wh::shopper_map_generator::keeps_style_bounds;
using wh::shopper_map_generator::LandMeasures;
using wh::shopper_map_generator::Mask;
using wh::shopper_map_generator::Measure;
using wh::shopper_map_generator::Paint;
using wh::shopper_map_generator::Share;
using wh::shopper_map_generator::ShopperStyle;

TEST_CASE("an empty map keeps no style's bounds", "[style_bounds]") {
    const LandMeasures measures(Canvas().land());
    const auto style = GENERATE(ShopperStyle::CITY, ShopperStyle::ROOMS, ShopperStyle::PLATFORMS, ShopperStyle::FLY);
    CHECK_FALSE(keeps_style_bounds(measures, style));
}

TEST_CASE("a map keeps its own style's bounds until part of it is closed off", "[style_bounds]") {
    // The first map the generator tries for seed 2.
    const Mask land = draw_shopper_map(ShopperStyle::CITY, RandomSource::derive(2, 4, 0));
    CHECK(keeps_style_bounds(LandMeasures(land), ShopperStyle::CITY));
    CHECK_FALSE(keeps_style_bounds(LandMeasures(land), ShopperStyle::FLY));
    Canvas canvas(land);
    canvas.rect(700, 200, 1200, 460);
    canvas.rect(710, 210, 1190, 450, Paint::AIR);
    const LandMeasures measures(canvas.land());
    const Share shut_in = measures.of(Measure::SHUT_IN);
    CHECK(100 * shut_in.part > shut_in.whole);
    CHECK_FALSE(keeps_style_bounds(measures, ShopperStyle::CITY));
}

TEST_CASE("a map the border cuts in two isn't kept, though players pass over it without one", "[style_bounds]") {
    // The second map tried for seed 32: its pillar goes up into the border.
    const LandMeasures measures(draw_shopper_map(ShopperStyle::FLY, RandomSource::derive(32, 4, 1)));
    CHECK(measures.of(Measure::SHUT_IN).part == 0);
    const Share cut_off = measures.of(Measure::SHUT_IN_BORDER);
    CHECK(10 * cut_off.part > 4 * cut_off.whole);
    CHECK_FALSE(keeps_style_bounds(measures, ShopperStyle::FLY));
}
