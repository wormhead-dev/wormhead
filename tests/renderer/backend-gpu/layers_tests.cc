// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu layers: which layers cast the drop shadow, which take it
// and which are part of the world the effects work on.
#include <wh/renderer/gpu/layers.hh>

#include <catch2/catch_test_macros.hpp>

using wh::renderer::gpu::casts_shadow;
using wh::renderer::gpu::in_world;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::shadow_falls_on;

TEST_CASE("the land, the things in the world and readable marks cast the shadow", "[layers]") {
    CHECK(casts_shadow(Layer::LAND));
    CHECK(casts_shadow(Layer::OBJECT));
    CHECK(casts_shadow(Layer::READABLE));
    CHECK_FALSE(casts_shadow(Layer::BACK));
    CHECK_FALSE(casts_shadow(Layer::WATER));
    CHECK_FALSE(casts_shadow(Layer::WATER_SHADOW));
    CHECK_FALSE(casts_shadow(Layer::FRONT));
    CHECK_FALSE(casts_shadow(Layer::HUD));
}

TEST_CASE("the shadow falls on the background and the water behind the land", "[layers]") {
    CHECK(shadow_falls_on(Layer::BACK));
    CHECK(shadow_falls_on(Layer::WATER_SHADOW));
    CHECK_FALSE(shadow_falls_on(Layer::LAND));
    CHECK_FALSE(shadow_falls_on(Layer::OBJECT));
    CHECK_FALSE(shadow_falls_on(Layer::WATER));
    CHECK_FALSE(shadow_falls_on(Layer::READABLE));
    CHECK_FALSE(shadow_falls_on(Layer::FRONT));
    CHECK_FALSE(shadow_falls_on(Layer::HUD));
}

TEST_CASE("the effects work on the world and on the water behind the land, never on readable marks or the HUD",
          "[layers]") {
    CHECK(in_world(Layer::BACK));
    CHECK(in_world(Layer::LAND));
    CHECK(in_world(Layer::OBJECT));
    CHECK(in_world(Layer::WATER));
    CHECK(in_world(Layer::WATER_SHADOW));
    CHECK_FALSE(in_world(Layer::READABLE));
    CHECK_FALSE(in_world(Layer::FRONT));
    CHECK_FALSE(in_world(Layer::HUD));
}
