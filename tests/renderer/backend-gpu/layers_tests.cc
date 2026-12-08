// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu layers: which of a frame's layers cast the drop shadow.
#include <wh/renderer/gpu/layers.hh>

#include <catch2/catch_test_macros.hpp>

using wh::renderer::gpu::casts_shadow;
using wh::renderer::gpu::Layer;

TEST_CASE("only the land and the things in the world cast the shadow", "[layers]") {
    CHECK(casts_shadow(Layer::LAND));
    CHECK(casts_shadow(Layer::OBJECT));
    CHECK_FALSE(casts_shadow(Layer::BACK));
    CHECK_FALSE(casts_shadow(Layer::WATER));
    CHECK_FALSE(casts_shadow(Layer::FRONT));
    CHECK_FALSE(casts_shadow(Layer::HUD));
}
