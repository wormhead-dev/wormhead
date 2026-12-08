// SPDX-License-Identifier: GPL-3.0-or-later
// wh::sim shot looks: the looks a homing, walking or burrowing shot keeps in
// its other settings read back as they were written, from the words they
// share with a bouncing shot.
#include <wh/sim/state/shot_looks.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::sim;

TEST_CASE("a homing shot's second look is its bounce and friction", "[shot-looks]") {
    ShotConfig shot{};
    set_homing_look(shot, {.sprite = 58, .spin = 2});
    CHECK(shot.bounce_percent == 58);
    CHECK(shot.friction_percent == 2);
    CHECK(homing_look(shot).sprite == 58);
    CHECK(homing_look(shot).spin == 2);
}

TEST_CASE("a walking shot with a first air sprite takes to the air, drawn at its lift", "[shot-looks]") {
    ShotConfig shot{};
    CHECK_FALSE(takes_to_the_air(shot));
    set_walk_sprites(shot, {154, 155});
    set_walk_lift(shot, -10);
    CHECK(takes_to_the_air(shot));
    CHECK(walk_sprites(shot) == WalkSprites{154, 155});
    CHECK(walk_lift(shot) == -10);
    CHECK(shot.bounces_left == -10);
}

TEST_CASE("a burrowing shot's four sprites are its bounce settings", "[shot-looks]") {
    ShotConfig shot{};
    set_dig_sprites(shot, {158, 159, 160, 160});
    CHECK(dig_sprites(shot) == DigSprites{158, 159, 160, 160});
    CHECK(shot.unknown_1 == 158);
    CHECK(shot.bounce_directions == std::uint32_t{159});
    CHECK(shot.reflect_percent == 160);
    CHECK(shot.unknown_2 == 160);
}
