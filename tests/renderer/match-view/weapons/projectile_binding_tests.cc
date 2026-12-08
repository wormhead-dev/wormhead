// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's projectile binding: what the shot's drawing and
// its off-map pointer read from a wh-sim match and the place it is drawn at.
#include <wh/renderer/match_view/weapons/projectile_binding.hh>
#include <wh/sim/state/shot_looks.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>

using wh::math::Fixed;
using wh::renderer::match_view::HudLook;
using wh::renderer::match_view::ShotSpin;

namespace {

namespace sim = wh::sim;

HudLook look() {
    HudLook look{.between_steps = 0x2000, .frames_shown = 33};
    look.palette[7] = 70;
    look.palette[8] = 80;
    look.palette[9] = 90;
    return look;
}

sim::Projectile shot() {
    sim::Projectile shot{};
    sim::ProjectileBlock& block = shot.block;
    block.homing_started = 1;
    block.handle_slot = -1;
    block.direction = -1;
    block.fuse_left_ms = 2500;
    block.phase = sim::WalkPhase::LANDED;
    block.heading = 0x4000;
    block.gas_released = 1;
    block.dig_frames = 1;
    block.launch.team = 2;
    sim::ShotConfig& config = block.shot;
    config.sprite = 11;
    config.spin_mode = 2;
    sim::set_homing_look(config, {.sprite = 12, .spin = 3});
    config.flight = sim::Flight::WALKING;
    config.fuse_ms = 3000;
    config.fuse_shown_ms = 5000;
    sim::set_walk_sprites(config, {13, 14});
    sim::set_walk_lift(config, 6);
    config.alternate_sprite = 15;
    sim::set_dig_sprites(config, {16, 17, 18, 19});
    return shot;
}

}  // namespace

TEST_CASE("a projectile is drawn ahead when targetable and not held, or when a walking shot flies",
          "[projectile-binding]") {
    sim::Projectile projectile{};
    CHECK_FALSE(wh::renderer::match_view::projectile_drawn_ahead(projectile));
    projectile.entity.block.targetable = 1;
    CHECK(wh::renderer::match_view::projectile_drawn_ahead(projectile));
    projectile.entity.block.settle_hold = -1;
    CHECK_FALSE(wh::renderer::match_view::projectile_drawn_ahead(projectile));
    projectile.block.phase = sim::WalkPhase::FLYING;
    CHECK(wh::renderer::match_view::projectile_drawn_ahead(projectile));
}

TEST_CASE("a walking shot off its feet leans by the view's centre less its place, wrapping", "[projectile-binding]") {
    sim::Projectile projectile{};
    sim::EntityBlock drawn{};
    drawn.x = Fixed::from_raw(0x7FFF0000);
    CHECK(wh::renderer::match_view::projectile_lean(projectile, drawn, Fixed::from_int(-2)) == 0);
    projectile.block.phase = sim::WalkPhase::FLYING;
    CHECK(wh::renderer::match_view::projectile_lean(projectile, drawn, Fixed::from_int(-2)) == 0x7FFF0000);
    projectile.block.phase = sim::WalkPhase::LANDED;
    drawn.x = Fixed::from_int(30);
    CHECK(wh::renderer::match_view::projectile_lean(projectile, drawn, Fixed::from_int(10)) ==
          Fixed::from_int(-20).raw());
}

TEST_CASE("a projectile's sprite starts at its launch's speeds and a 25th of its place, as a word",
          "[projectile-binding]") {
    sim::Projectile projectile{};
    projectile.block.launch.x = Fixed::from_raw(1000);
    projectile.block.launch.y = Fixed::from_raw(1500);
    projectile.block.launch.speed_x = Fixed::from_raw(7);
    projectile.block.launch.speed_y = Fixed::from_raw(-3);
    CHECK(wh::renderer::match_view::first_projectile_phase(projectile) == 104);
    projectile.block.launch.speed_x = Fixed::from_raw(0x2FFFF);  // kept to a word
    CHECK(wh::renderer::match_view::first_projectile_phase(projectile) == ((0x2FFFF + 97) & 0xFFFF));
    projectile.block.launch.x = Fixed::from_raw(-1000);  // a signed division
    projectile.block.launch.y = Fixed::from_raw(-24);
    projectile.block.launch.speed_x = Fixed{};
    projectile.block.launch.speed_y = Fixed{};
    CHECK(wh::renderer::match_view::first_projectile_phase(projectile) == 0x10000 - 40);
}

TEST_CASE("a projectile's scene reads its shot, its block and where it is drawn", "[projectile-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    match->data.frame.frame = 400;
    match->data.frame.water_level = 900;
    match->data.handles.capacity = 0x200;
    sim::EntityBlock drawn{};
    drawn.x = Fixed::from_int(1);
    drawn.y = Fixed::from_int(2);
    drawn.speed_x = Fixed::from_int(3);
    drawn.speed_y = Fixed::from_int(4);
    drawn.angle = 5;
    drawn.spin = 6;
    drawn.targetable = 1;
    drawn.settle_hold = 1;
    drawn.drowned = 1;
    drawn.halve_impulse = 1;
    const wh::renderer::match_view::ObjectLabels labels{.precise = true};
    const wh::renderer::match_view::ProjectileScene scene =
        wh::renderer::match_view::projectile_scene(*match, shot(), drawn, look(), labels);
    CHECK(scene.x == Fixed::from_int(1));
    CHECK(scene.speed_y == Fixed::from_int(4));
    CHECK(scene.angle == 5);
    CHECK(scene.spin == 6);
    CHECK(scene.targetable);
    CHECK(scene.settle_hold);
    CHECK(scene.drowned);
    CHECK(scene.halve_impulse);
    CHECK(scene.handle == 0x200);
    CHECK(scene.direction == -1);
    CHECK(scene.look.sprite == 11);
    CHECK(scene.look.spin == ShotSpin::HEADING);
    CHECK(scene.homing_look.sprite == 12);
    CHECK(scene.homing_look.spin == ShotSpin::ROLL);
    CHECK(scene.homing_started);
    CHECK(scene.flight == sim::Flight::WALKING);
    CHECK(scene.fuse_left_ms == 2500);
    CHECK(scene.fuse_ms == 3000);
    CHECK(scene.fuse_shown_ms == 5000);
    CHECK(scene.walk_phase == sim::WalkPhase::LANDED);
    CHECK(scene.heading == 0x4000);
    CHECK(scene.walk_sprites == std::array<std::int32_t, 2>{13, 14});
    CHECK(scene.walk_lift == 6);
    CHECK(scene.alternate);
    CHECK(scene.alternate_sprite == 15);
    CHECK(scene.digging);
    CHECK(scene.dig_sprites == std::array<std::int32_t, 4>{16, 17, 18, 19});
    CHECK(scene.between_frames == 0x2000);
    CHECK(scene.frame == 400);
    CHECK(scene.water_level == 900);
    CHECK(scene.frame_count == 33);
    CHECK(scene.fuse_labels);
    CHECK(scene.background == 80);
    CHECK(scene.border == 70);
    CHECK(scene.highlight == 90);
    // Unlabelled, or not precise, no fuse label.
    CHECK_FALSE(
        wh::renderer::match_view::projectile_scene(*match, shot(), drawn, look(), {.tags_left_off = 3, .precise = true})
            .fuse_labels);
    CHECK_FALSE(wh::renderer::match_view::projectile_scene(*match, shot(), drawn, look(), {}).fuse_labels);
}

TEST_CASE("the pointer runs until the shot's drowning is handled, marked with its team's colour",
          "[projectile-binding]") {
    const auto match = std::make_unique<sim::MatchState>();
    const auto settings = std::make_unique<sim::SettingsBlock>();
    match->setup.map_left = Fixed::from_int(-10);
    match->setup.map_right = Fixed::from_int(10);
    match->setup.map_top = Fixed::from_int(-20);
    match->settings.logic_version = 300;
    settings->roster[1].speech_bank = 4;
    sim::Projectile projectile = shot();
    CHECK(wh::renderer::match_view::projectile_pointed_at(projectile));
    sim::EntityBlock drawn{};
    drawn.x = Fixed::from_int(-50);
    const wh::renderer::match_view::ProjectilePointerScene scene =
        wh::renderer::match_view::projectile_pointer_scene(*match, projectile, drawn, *settings, look());
    CHECK(scene.x == Fixed::from_int(-50));
    CHECK(scene.team == 2);
    CHECK(scene.team_marker == 4);
    CHECK(scene.map_left == Fixed::from_int(-10));
    CHECK(scene.map_right == Fixed::from_int(10));
    CHECK(scene.map_top == Fixed::from_int(-20));
    CHECK(scene.logic_version == 300);
    CHECK(scene.background == 80);
    CHECK(scene.border == 70);
    projectile.block.launch.team = 0;
    CHECK(
        wh::renderer::match_view::projectile_pointer_scene(*match, projectile, drawn, *settings, look()).team_marker ==
        0);
    projectile.block.drowned_handled = 1;
    CHECK_FALSE(wh::renderer::match_view::projectile_pointed_at(projectile));
}

TEST_CASE("a shot's sprite turns as the match tells, from 0 at a take-off", "[projectile-binding]") {
    wh::renderer::match_view::ProjectileLook look{.phase = 0x100};
    wh::renderer::match_view::spin_projectile(look, {.turn = 0x20});
    CHECK(look.phase == 0x120);
    wh::renderer::match_view::spin_projectile(look, {.from_zero = true, .turn = 7});
    CHECK(look.phase == 7);
}

TEST_CASE("message PRESENTATION rolls a spin mode 3 look by its speed, a walking one only walking above the water",
          "[projectile-binding]") {
    struct Case {
        std::int32_t spin_mode;
        bool homing;
        sim::Flight flight;
        std::uint32_t drowned;
        sim::WalkPhase phase;
        bool rolls;
    };

    for (const Case test : {Case{3, false, sim::Flight::BALLISTIC, 1, sim::WalkPhase::FLYING, true},
                            Case{3, false, sim::Flight::WALKING, 0, sim::WalkPhase::WALKING, true},
                            Case{3, false, sim::Flight::WALKING, 1, sim::WalkPhase::WALKING, false},
                            Case{3, false, sim::Flight::WALKING, 0, sim::WalkPhase::FLYING, false},
                            Case{1, false, sim::Flight::BALLISTIC, 0, sim::WalkPhase::WALKING, false},
                            Case{1, true, sim::Flight::BALLISTIC, 0, sim::WalkPhase::WALKING, true}}) {
        CAPTURE(test.spin_mode, test.homing, test.drowned);
        sim::Projectile rolled{};
        rolled.block.shot.spin_mode = test.spin_mode;
        rolled.block.shot.friction_percent = 3;  // the homing look's spin
        rolled.block.homing_started = test.homing ? 1 : 0;
        rolled.block.shot.flight = test.flight;
        rolled.block.phase = test.phase;
        rolled.entity.block.drowned = test.drowned;
        rolled.entity.block.speed_x = Fixed::from_raw(-0x30000);
        wh::renderer::match_view::ProjectileLook look{.phase = 0xF000};
        wh::renderer::match_view::roll_projectile(look, rolled);
        CHECK(look.phase == (test.rolls ? (0xF000 + (0x30000 / 100) + 0xCCC) & 0xFFFF : 0xF000));
    }
}
