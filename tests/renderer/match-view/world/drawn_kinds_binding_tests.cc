// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's binding of the arrow, the gas cloud, the decor
// sprite, a strike's carrier and the Dragon Ball.
#include <wh/renderer/match_view/world/drawn_kinds_binding.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <memory>

using wh::math::Fixed;

namespace {

namespace sim = wh::sim;

}  // namespace

TEST_CASE("an arrow points its heading and is under water drowned or held back", "[drawn-kinds-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    match->data.handles.handle_to_slot[2] = 6;
    sim::Arrow arrow{};
    arrow.block.handle_slot = 2;
    arrow.block.heading = 0x1234;
    sim::EntityBlock drawn{};
    drawn.x = Fixed::from_int(3);
    drawn.y = Fixed::from_int(4);
    wh::renderer::match_view::ArrowScene scene = wh::renderer::match_view::arrow_scene(*match, arrow, drawn);
    CHECK(scene.x == Fixed::from_int(3));
    CHECK(scene.y == Fixed::from_int(4));
    CHECK(scene.handle == 6);
    CHECK_FALSE(scene.under_water);
    CHECK(scene.angle == 0x1234);
    drawn.drowned = 1;
    CHECK(wh::renderer::match_view::arrow_scene(*match, arrow, drawn).under_water);
    drawn.drowned = 0;
    drawn.halve_impulse = 1;
    CHECK(wh::renderer::match_view::arrow_scene(*match, arrow, drawn).under_water);
}

TEST_CASE("a gas cloud's ring; its rise first from logic version 84 to 131", "[drawn-kinds-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    sim::GasCloud cloud{};
    cloud.block.x = Fixed::from_int(1);
    cloud.block.y = Fixed::from_int(2);
    cloud.block.speed_x = Fixed::from_int(3);
    cloud.block.speed_y = Fixed::from_int(4);
    cloud.block.age = 0x100;
    cloud.block.ageing = 0x200;
    cloud.block.sprite = 0x200260;
    cloud.block.sprite_frame = 0x70005;
    cloud.block.rise = Fixed::from_raw(-9830);
    match->settings.logic_version = 84;
    wh::renderer::match_view::ScatterRing ring = wh::renderer::match_view::gas_cloud_ring(*match, cloud);
    CHECK(ring.x == Fixed::from_int(1));
    CHECK(ring.y == Fixed::from_int(2));
    CHECK(ring.speed_x == Fixed::from_int(3));
    CHECK(ring.speed_y == Fixed::from_int(4));
    CHECK(ring.age == 0x100);
    CHECK(ring.age_step == 0x200);
    CHECK(ring.sprite == 0x200260);
    CHECK(ring.key == wh::renderer::SortKey{0x70005});
    CHECK(ring.lift == Fixed::from_raw(-9830));
    CHECK(ring.lift_first);
    match->settings.logic_version = 131;
    CHECK(wh::renderer::match_view::gas_cloud_ring(*match, cloud).lift_first);
    match->settings.logic_version = 132;
    CHECK_FALSE(wh::renderer::match_view::gas_cloud_ring(*match, cloud).lift_first);
    match->settings.logic_version = 83;
    CHECK_FALSE(wh::renderer::match_view::gas_cloud_ring(*match, cloud).lift_first);
    match->settings.logic_version = std::numeric_limits<std::int32_t>::min();
    CHECK_FALSE(wh::renderer::match_view::gas_cloud_ring(*match, cloud).lift_first);
}

TEST_CASE("a strike's carrier wears its weapon's look and flies its way across", "[drawn-kinds-binding]") {
    sim::AirStrike strike{};
    strike.block.x = Fixed::from_int(-100);
    strike.block.y = Fixed::from_int(-208);
    strike.block.age = 0x8000;
    strike.block.weapon.one_by_one = 0x2A0;
    strike.block.weapon.spacing = 30;
    strike.block.launch.speed_x = Fixed::from_int(-1);
    const wh::renderer::match_view::ClusterDropScene scene =
        wh::renderer::match_view::air_strike_carrier(strike, 0x4000);
    CHECK(scene.x == Fixed::from_int(-100));
    CHECK(scene.y == Fixed::from_int(-208));
    CHECK(scene.time == 0x8000);
    CHECK(scene.sprite == 0x2A0u);
    CHECK(scene.spacing == 30);
    CHECK(scene.heading == -0x10000);
    CHECK(scene.between_frames == 0x4000);
}

TEST_CASE("the Dragon Ball spins its sprite and flies its speed across", "[drawn-kinds-binding]") {
    sim::DragonBall ball{};
    ball.block.x = Fixed::from_int(5);
    ball.block.y = Fixed::from_int(6);
    ball.block.spin = 6553;
    ball.block.sprite = 0x1F0;
    ball.block.launch.speed_x = Fixed::from_raw(0x18000);
    const wh::renderer::match_view::LevelFlyerScene scene = wh::renderer::match_view::dragon_ball_flyer(ball, 0x8000);
    CHECK(scene.x == Fixed::from_int(5));
    CHECK(scene.y == Fixed::from_int(6));
    CHECK(scene.spin == 6553);
    CHECK(scene.sprite == 0x1F0u);
    CHECK(scene.speed == 0x18000);
    CHECK(scene.between_frames == 0x8000);
}

TEST_CASE("a decor sprite sorts by its depth and drifts with the wind", "[drawn-kinds-binding]") {
    sim::Decor decor{};
    decor.block.depth = Fixed::from_int(25);
    decor.block.frame = 7;
    decor.block.sprite = 300;
    decor.block.x = Fixed::from_int(10);
    decor.block.y = Fixed::from_int(20);
    decor.block.drift = Fixed::from_int(1);
    decor.block.wind = Fixed::from_raw(0x100);
    const wh::renderer::match_view::Decor sprite = wh::renderer::match_view::decor_sprite(decor);
    CHECK(sprite.key == wh::renderer::SortKey{Fixed::from_int(25).raw()});
    CHECK(sprite.phase == 7);
    CHECK(sprite.sprite == 300);
    CHECK(sprite.x == Fixed::from_int(10));
    CHECK(sprite.y == Fixed::from_int(20));
    CHECK(sprite.drift == Fixed::from_int(1));
    CHECK(sprite.wind == Fixed::from_raw(0x100));
}
