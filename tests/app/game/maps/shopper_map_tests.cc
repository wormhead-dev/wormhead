// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>
#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/maps/shopper_map.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <utility>

namespace {

using wh::game::shopper_land;
using wh::shopper_map_generator::ShopperStyle;

constexpr std::uint32_t SEED = 0x1234'5678;

}  // namespace

TEST_CASE("a Shopper map's land is the generator's, as a drawn map's file holds it", "[game]") {
    const auto style = GENERATE(ShopperStyle::CITY, ShopperStyle::ROOMS, ShopperStyle::PLATFORMS, ShopperStyle::FLY);
    const auto land = shopper_land({.style = style, .seed = SEED});
    REQUIRE(land.has_value());
    const auto picture = wh::assets::ltri::decode(land.value());
    REQUIRE(picture);
    CHECK(picture->width == wh::assets::CLASSIC_MAP_WIDTH);
    CHECK(picture->height == wh::assets::CLASSIC_MAP_HEIGHT);
    const auto drawn = wh::shopper_map_generator::generate_shopper_map({.style = style, .seed = SEED});
    REQUIRE(drawn.has_value());
    CHECK(picture->pixels == drawn.value().pixels);
}

TEST_CASE("no attempt at a Shopper map makes no land", "[game]") {
    CHECK_FALSE(shopper_land({.style = ShopperStyle::CITY, .seed = SEED, .attempts = 0}).has_value());
}

TEST_CASE("the game builds the Map editor's Shopper map on its theme, with places for worms", "[game]") {
    wh::match_setup::test::SyntheticGame game;
    wh::testing::install_match_files(game);
    wh::game::MapEdit edit(wh::game::seeded_map(SEED));
    edit.roll(wh::game::FIRST_SHOPPER_SHAPE + std::to_underlying(ShopperStyle::ROOMS), SEED, SEED);
    REQUIRE(edit.making().has_value());
    edit.take_shopper_land(shopper_land(edit.making().value()));
    REQUIRE(edit.drawn());
    const auto map = wh::game::build_match_map(edit.source(), game.folder().root());
    REQUIRE(map);
    CHECK(map->worm_places > 0);
    CHECK(map->theme == wh::game::theme_name(edit.map().terrain().index));
}
