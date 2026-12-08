// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_landscape: the records the landscape entity's
// drawing pushes at each detail level, with the sky's options, in WA.exe's
// order.
#include <wh/renderer/match_view/world/landscape_draw.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <vector>

using wh::math::Fixed;
using wh::renderer::FillArea;
using wh::renderer::ImageId;
using wh::renderer::LayerSprite;
using wh::renderer::Record;
using wh::renderer::SortKey;
using wh::renderer::match_view::LandscapeScene;
namespace renderer = wh::renderer;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

constexpr Fixed LOWEST = Fixed::from_raw(std::numeric_limits<std::int32_t>::min());
// 0x7FFFFFFF as the fill pusher rounds it.
constexpr Fixed HIGHEST = Fixed::from_raw(0x7FFF0000);

LandscapeScene scene(std::int32_t detail) {
    LandscapeScene made;
    made.land_x = px(10);
    made.land_y = px(20);
    made.map_width = 1921;
    made.wave_phase = 0x100;
    made.sky_bands = {21, 22, 23};
    made.sky_band_count = 3;
    made.water_line = 500;
    made.between_steps = 1000;
    made.detail = detail;
    made.sky_gradient = ImageId{7};
    made.map_left = px(-100);
    made.map_right = px(2000);
    made.map_top = px(-300);
    made.map_bottom = px(700);
    made.map_height = 696;
    made.backdrop_colour = 11;
    made.water_colour = 12;
    return made;
}

std::vector<Record> drawn(const LandscapeScene& scene) {
    renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_landscape(scene, list).has_value());
    return {list.records().begin(), list.records().end()};
}

// A water row: centred on the map, its own depth for X, tiled sprite 620.
Record row(std::int32_t key, std::int32_t y, std::int32_t depth, std::int32_t phase) {
    return LayerSprite{.key = SortKey{key},
                       .projection = LayerSprite::OVERRIDE_X,
                       .x = px(960),
                       .y = px(y),
                       .override_depth = px(depth),
                       .sprite = 0x1026C,
                       .phase = phase};
}

Record water(std::int32_t key, Fixed top, Fixed bottom) {
    return FillArea{
        .key = SortKey{key}, .colour = 12, .left = px(-100), .top = top, .right = px(2000), .bottom = bottom};
}

// The waves 1000/65536 of a step on: (0x7AE * 1000) >> 16 = 29, plus the
// entity's 0x100; each row a fifth of a cycle on.
constexpr std::int32_t PHASE = 285;

}  // namespace

TEST_CASE("the full detail draws every row, back.spr, the gradient's strips and the water", "[landscape]") {
    const std::vector<Record> expected{
        renderer::Landscape{.x = px(10), .y = px(20), .max_height = 500},
        row(0x1FFFE, 536, -50, (PHASE - (2 * 0x3333)) & 0xFFFF),
        row(0x1FFFF, 516, -30, (PHASE - 0x3333) & 0xFFFF),
        row(0x20000, 496, -10, PHASE),
        row(0x1A0001, 476, 10, PHASE + 0x3333),
        row(0x1A0002, 456, 30, PHASE + (2 * 0x3333)),
        LayerSprite{.key = SortKey{0x1A0013},
                    .projection = LayerSprite::OVERRIDE_X,
                    .x = px(960),
                    .y = px(572),
                    .override_depth = px(50),
                    .sprite = 0x1026D,
                    .phase = 0},
        renderer::TiledBackground{.depth = px(100), .image = ImageId{7}, .screen_anchored = false},
        FillArea{.key = SortKey{0x1AFC18},
                 .colour = 21,
                 .left = LOWEST,
                 .top = LOWEST,
                 .right = HIGHEST,
                 .bottom = px(-256),
                 .depth = px(100)},
        water(0x1A0004, px(456), px(500)),
        water(0x20001, px(496), px(540)),
        water(0x170000, px(540), HIGHEST),
    };
    CHECK(drawn(scene(5)) == expected);
}

TEST_CASE("the lowest detail draws the front row, a flat sky and the water body", "[landscape]") {
    const std::vector<Record> expected{
        renderer::Landscape{.x = px(10), .y = px(20), .max_height = 500},
        row(0x20000, 496, -10, PHASE),
        FillArea{.key = SortKey{0x1B0000},
                 .colour = 11,
                 .left = px(-100),
                 .top = px(-300),
                 .right = px(2000),
                 .bottom = px(700)},
        water(0x170000, px(496), HIGHEST),
    };
    CHECK(drawn(scene(0)) == expected);

    // CaptureTransparentPNGs makes the flat sky colour 0.
    LandscapeScene transparent = scene(1);
    transparent.transparent_capture = true;
    const std::vector<Record> sky_and_rows = drawn(transparent);
    REQUIRE(sky_and_rows.size() == 7);
    CHECK(std::get<FillArea>(sky_and_rows[4]).colour == 0);
}

TEST_CASE("detail 2 draws the sky in bands sharing the map's height", "[landscape]") {
    // (696 + 220) / 3 = 305 rows a band, from 256 above the map's top.
    const auto band = [](std::int32_t colour, std::int32_t top, std::int32_t bottom) {
        return FillArea{.key = SortKey{0x1B0000},
                        .colour = colour,
                        .left = px(-100),
                        .top = px(top),
                        .right = px(2000),
                        .bottom = px(bottom)};
    };
    const std::vector<Record> records = drawn(scene(2));
    const std::vector<Record> sky(records.begin() + 6, records.begin() + 10);
    CHECK(sky == std::vector<Record>{band(21, -256, 49), band(22, 49, 354), band(23, 354, 659),
                                     FillArea{.key = SortKey{0x1B0001},
                                              .colour = 21,
                                              .left = px(-100),
                                              .top = px(-300),
                                              .right = px(2000),
                                              .bottom = px(-256)}});
    // No back.spr below detail 5.
    CHECK(std::get<LayerSprite>(records[5]).key == SortKey{0x1A0002});

    // The bands also replace the gradient when its smoothing is off.
    LandscapeScene bands_instead = scene(3);
    bands_instead.sky_in_bands = true;
    CHECK(drawn(bands_instead) == records);
}

TEST_CASE("a fixed gradient sits at depth 4 on the screen's left edge", "[landscape]") {
    LandscapeScene fixed = scene(3);
    fixed.sky_fixed = true;
    const std::vector<Record> records = drawn(fixed);
    CHECK(records[6] ==
          Record{renderer::TiledBackground{.depth = px(4), .image = ImageId{7}, .screen_anchored = true}});
    CHECK(std::get<FillArea>(records[7]).depth == px(4));
}

TEST_CASE("the band count: none is WA.exe's division fault, a negative one draws no bands", "[landscape]") {
    LandscapeScene none = scene(2);
    none.sky_band_count = 0;
    renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_landscape(none, list) ==
          std::unexpected(wh::renderer::match_view::LandscapeDrawError::NO_SKY_BANDS));

    LandscapeScene negative = scene(2);
    negative.sky_band_count = -1;
    const std::vector<Record> records = drawn(negative);
    CHECK(std::get<FillArea>(records[6]).key == SortKey{0x1B0001});

    LandscapeScene many = scene(2);
    many.sky_band_count = 25;
    CHECK(drawn(many).size() == 6 + 20 + 1 + 3);
}
