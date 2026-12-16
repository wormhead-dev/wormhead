// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/draw_layers.hh>

#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/list/sort_key.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <utility>

using wh::game::layer_of;
using wh::renderer::SortKey;
using wh::renderer::gpu::Layer;

TEST_CASE("a draw's depth key tells its layer", "[game]") {
    const auto [key, layer] = GENERATE(
        // The sky's strips, and the furthest key.
        std::pair(0x1B0000, Layer::BACK), std::pair(0x180001, Layer::BACK), std::pair(INT32_MAX, Layer::BACK),
        // The landscape.
        std::pair(0x180000, Layer::LAND),
        // The water's body, the near water's keys and the two nearest front
        // wave rows.
        std::pair(0x170000, Layer::WATER), std::pair(0x20001, Layer::WATER), std::pair(0x20000, Layer::WATER),
        std::pair(0x1FFFF, Layer::WATER), std::pair(0x1FFFE, Layer::WATER),
        // The waves behind the land and the water band behind it: water for
        // effects, still taking the drop shadow.
        std::pair(0x1A0001, Layer::WATER_SHADOW), std::pair(0x1A0002, Layer::WATER_SHADOW),
        std::pair(0x1A0004, Layer::WATER_SHADOW),
        // The theme's back sprite is scenery behind the land.
        std::pair(0x1A0013, Layer::BACK),
        // The things between the land and the water, on either side of the
        // water's body.
        std::pair(0x17FFFF, Layer::OBJECT), std::pair(0x170001, Layer::OBJECT), std::pair(0x16FFFF, Layer::OBJECT),
        std::pair(0x20002, Layer::OBJECT),
        // In front of the near water, down to the HUD's.
        std::pair(0x1FFFD, Layer::FRONT), std::pair(0x11, Layer::FRONT),
        // The HUD.
        std::pair(0x10, Layer::HUD), std::pair(0, Layer::HUD), std::pair(-1, Layer::HUD),
        std::pair(INT32_MIN, Layer::HUD));
    CAPTURE(key);
    CHECK(layer_of(SortKey{key}) == layer);
}

TEST_CASE(
    "a readable draw that would be an object becomes READABLE, while front and HUD readable draws keep their layer",
    "[game]") {
    // Object keys: the labels, figures and objects between the water and the
    // land.
    for (const std::int32_t key : {0x17FFFF, 0x170001, 0x16FFFF, 0x20002, 0xD0100, 0x50000}) {
        CAPTURE(key);
        CHECK(layer_of(SortKey{key}, true) == Layer::READABLE);
    }

    // Front and HUD draws were not casters before and stay out of the shadow.
    CHECK(layer_of(SortKey{0x10000}, true) == Layer::FRONT);  // crosshair
    CHECK(layer_of(SortKey{0x18000}, true) == Layer::FRONT);  // team cursor
    CHECK(layer_of(SortKey{0x100}, true) == Layer::FRONT);    // crate pointer
    CHECK(layer_of(SortKey{0x2}, true) == Layer::HUD);
    CHECK(layer_of(SortKey{0x180000}, true) == Layer::LAND);
    CHECK(layer_of(SortKey{0x170000}, true) == Layer::WATER);
    CHECK(layer_of(SortKey{0x1B0000}, true) == Layer::BACK);
}
