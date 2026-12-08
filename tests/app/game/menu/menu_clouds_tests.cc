// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/menu_clouds.hh>

#include <wh/math/fixed.hh>
#include <wh/renderer/art/sky_gradient.hh>
#include <wh/sim/effects/decor_scatter.hh>
#include <wh/sim/effects/decor_step.hh>
#include <wh/sim/state/decor.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using wh::game::MenuClouds;
using wh::math::Fixed;
using wh::renderer::STOCK_MAP_HEIGHT;
using wh::sim::DecorBlock;

namespace {

constexpr std::int32_t WIDTH = 640;
// The map is the picture's width and this much more past each side.
constexpr std::int32_t MAP_MARGIN = 128;
// A cloud comes back this far past the map's sides.
constexpr std::int32_t WRAP_MARGIN = 128;
// WA's decor over a map without a border.
constexpr std::size_t WA_DECOR_COUNT = 32;

std::vector<DecorBlock> scattered(std::int32_t width) {
    return wh::sim::scatter_decor(Fixed::from_int(-MAP_MARGIN), Fixed::from_int(width + MAP_MARGIN), STOCK_MAP_HEIGHT,
                                  false);
}

void check_same_place(std::span<const DecorBlock> clouds, const std::vector<DecorBlock>& expected) {
    REQUIRE(clouds.size() == expected.size());

    for (std::size_t cloud = 0; cloud < clouds.size(); ++cloud) {
        CHECK(clouds[cloud].x == expected[cloud].x);
        CHECK(clouds[cloud].y == expected[cloud].y);
        CHECK(clouds[cloud].frame == expected[cloud].frame);
        CHECK(clouds[cloud].sprite == expected[cloud].sprite);
    }
}

}  // namespace

TEST_CASE("the menu's clouds are WA's, scattered over a map as wide as the picture", "[game]") {
    const MenuClouds clouds(WIDTH);
    CHECK(clouds.blocks().size() == WA_DECOR_COUNT);
    check_same_place(clouds.blocks(), scattered(WIDTH));
    // cloudl.spr, cloudm.spr and clouds.spr, a third each, the farthest first.
    CHECK(clouds.sprites() == std::vector<std::uint16_t>{618, 617, 616});
    CHECK(clouds.band_top() == (STOCK_MAP_HEIGHT / 16) - 256);
}

TEST_CASE("a step moves the menu's clouds as the decor's handler moves them", "[game]") {
    MenuClouds clouds(WIDTH);
    clouds.step();

    std::vector<DecorBlock> expected = scattered(WIDTH);
    for (DecorBlock& cloud : expected) {
        wh::sim::step_decor(cloud, Fixed::from_int(-MAP_MARGIN), Fixed::from_int(WIDTH + MAP_MARGIN));
    }

    check_same_place(clouds.blocks(), expected);
}

TEST_CASE("resized, the menu's clouds stay where they are and wrap on the new map's sides", "[game]") {
    constexpr std::int32_t NARROWER = 320;
    constexpr std::int32_t STEPS = 2000;
    MenuClouds clouds(WIDTH);
    clouds.resize(NARROWER);
    check_same_place(clouds.blocks(), scattered(WIDTH));

    // Long enough for every cloud to cross the narrower map: each stays
    // within its sides and the wrap's margin.
    const Fixed leftmost = Fixed::from_int(-MAP_MARGIN - WRAP_MARGIN);
    const Fixed rightmost = Fixed::from_int(NARROWER + MAP_MARGIN + WRAP_MARGIN);
    for (std::int32_t step = 0; step < STEPS; ++step) {
        clouds.step();
    }

    for (const DecorBlock& cloud : clouds.blocks()) {
        CHECK(cloud.x >= leftmost);
        CHECK(cloud.x <= rightmost);
    }
}
