// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_debris: each particle moved on by the
// display's place between steps, on the debris parallax layer, front to back.
#include <wh/renderer/match_view/world/debris_draw.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::math::Fixed;
using wh::renderer::LayerSprite;
using wh::renderer::Record;
using wh::renderer::SortKey;
using wh::renderer::match_view::DebrisParticle;
using wh::renderer::match_view::DebrisScene;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

std::vector<Record> drawn(const DebrisScene& scene) {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_debris(scene, list);
    return {list.records().begin(), list.records().end()};
}

}  // namespace

TEST_CASE("debris moves on by its velocity and the display's place between steps", "[debris]") {
    const std::vector<DebrisParticle> particles{
        {.x = px(100),
         .y = px(50),
         .x_velocity = px(8),
         .y_velocity = px(-4),
         .parallax_scale = Fixed::from_raw(0x8000),
         .phase = 0x1000,
         .fall_rate = 300},
        {.x = px(7), .y = px(9), .parallax_scale = px(1), .phase = 5},
    };
    // Half a step on: x moves 8 * 1/2 * 1/2 = 2, y -4 * 1/2 = -2, the phase
    // 300 / 2 = 150.
    const DebrisScene scene{
        .particles = particles, .between_steps = 0x8000, .parallax_depth = px(20), .sudden_death_mine = false};
    const auto layer = [](std::int32_t key, Fixed x, Fixed y, std::uint32_t sprite, std::int32_t phase, Fixed depth) {
        return Record{LayerSprite{.key = SortKey{key},
                                  .projection = LayerSprite::OVERRIDE_X | LayerSprite::PARALLAX,
                                  .x = x,
                                  .y = y,
                                  .override_depth = depth,
                                  .sprite = sprite,
                                  .phase = phase}};
    };
    CHECK(drawn(scene) == std::vector<Record>{layer(0x19FFFF, px(102), px(48), 622, 0x1000 + 150, px(20)),
                                              layer(0x19FFFE, px(7), px(9), 622, 5, px(20))});

    // A layer at depth 50 or more sorts 0x10000 further back; after a
    // sudden-death mine the debris is sprite 106.
    DebrisScene deep = scene;
    deep.parallax_depth = px(50);
    deep.sudden_death_mine = true;
    CHECK(drawn(deep) == std::vector<Record>{layer(0x1AFFFF, px(102), px(48), 106, 0x1000 + 150, px(50)),
                                             layer(0x1AFFFE, px(7), px(9), 106, 5, px(50))});
    CHECK(drawn(DebrisScene{}).empty());
}
