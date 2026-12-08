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
        // The water's body and the near water's two keys.
        std::pair(0x170000, Layer::WATER), std::pair(0x20001, Layer::WATER), std::pair(0x20000, Layer::WATER),
        // The things between the land and the water, on either side of the
        // water's body.
        std::pair(0x17FFFF, Layer::OBJECT), std::pair(0x170001, Layer::OBJECT), std::pair(0x16FFFF, Layer::OBJECT),
        std::pair(0x20002, Layer::OBJECT),
        // In front of the near water, down to the HUD's.
        std::pair(0x1FFFF, Layer::FRONT), std::pair(0x11, Layer::FRONT),
        // The HUD.
        std::pair(0x10, Layer::HUD), std::pair(0, Layer::HUD), std::pair(-1, Layer::HUD),
        std::pair(INT32_MIN, Layer::HUD));
    CAPTURE(key);
    CHECK(layer_of(SortKey{key}) == layer);
}
