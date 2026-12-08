// SPDX-License-Identifier: GPL-3.0-or-later
// Gunfire (weapons/gunfire.cc): the fan of pellets, each a ray to the
// nearest entity or solid pixel that warns and strikes where it stops.
#include <match/draws.hh>
#include <weapons/gunfire.hh>
#include <worms/worm.hh>

#include <wh/sim/events/effects_thrown.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::put_word;

namespace {

constexpr std::uint32_t WORM_LAYERS = layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::MOVING_WORMS);

// A gun of one pellet, no fan, 25 damage, push 100, blast kind 2 and a range
// of 200 pixels, hitting worms and, with `ground`, the landscape.
WeaponDef shotgun(bool ground = false, std::int32_t pellets = 1, std::int32_t spread = 0) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::AIMED;
    weapon.options = 2;
    put_word(weapon, 0x48, pellets);
    put_word(weapon, 0x4C, spread);
    put_word(weapon, 0x50, static_cast<std::int32_t>(WORM_LAYERS | (ground ? 2U : 0U)));
    put_word(weapon, 0x58, 100);
    put_word(weapon, 0x5C, 25);
    put_word(weapon, 0x64, 2);
    put_word(weapon, 0x68, 200);
    return weapon;
}

// Worm 1 of team 1 at (10, 30) shoots right; worm 1 of team 2 stands at
// (`x`, 30).
TestWorld range(std::int32_t x) {
    TestWorld world({1, 1});
    world.place_worm(1, 1, 10, 30);
    world.place_worm(2, 1, x, 30);
    Worm& shooter = world.worm(1, 1);
    shooter.block.burst_shots = 1;
    shooter.block.burst_length = 1;
    return world;
}

LaunchParams aimed_right(TestWorld& world) {
    LaunchParams shot;
    shot.team = 1;
    shot.worm = 1;
    shot.x = world.worm(1, 1).entity.block.x;
    shot.y = world.worm(1, 1).entity.block.y;
    shot.speed_x = Fixed::from_int(1);
    return shot;
}

void shoot(TestWorld& world, const WeaponDef& weapon) {
    const LaunchParams shot = aimed_right(world);
    world.call(world.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { fire_gun(delivery, weapon, shot); });
}

std::int32_t ray(TestWorld& world, std::int32_t range_pixels = 200, std::uint32_t layers = WORM_LAYERS) {
    return ray_to_entity(world.state, world.worm_id(1, 1), 10, 30, 0x10000, 0, range_pixels, layers);
}

}  // namespace

TEST_CASE("a pellet's ray finds the nearest entity more than 10 pixels on and within its range", "[gunfire]") {
    TestWorld world = range(50);
    CHECK(ray(world) == 40);
    // Not past the range, not 10 pixels or nearer, not off the struck lists.
    CHECK(ray(world, 40) == -1);
    TestWorld near = range(20);
    CHECK(ray(near) == -1);
    CHECK(ray(world, 200, layer_bit(Layer::GRAVESTONES)) == -1);
    // 15 pixels off the line still hits; 16 does not.
    world.worm(2, 1).entity.block.y = Fixed::from_int(45);
    CHECK(ray(world) == 40);
    world.worm(2, 1).entity.block.y = Fixed::from_int(46);
    CHECK(ray(world) == -1);
    // The nearer of two.
    TestWorld two = range(80);
    two.add_stone(60, 30, layer_bit(Layer::LANDSCAPE), Layer::MOVING_WORMS);
    CHECK(ray(two) == 50);
}

TEST_CASE("layer 10's entities are hit within 8 pixels, and phasing from 2 lets a side through", "[gunfire]") {
    TestWorld small = range(200);
    small.add_stone(50, 37, layer_bit(Layer::LANDSCAPE), static_cast<Layer>(10));
    CHECK(ray(small, 200, 1U << 10) == 40);
    small.state.world.entities.empty_slot(small.worm_id(2, 1));
    TestWorld far = range(200);
    far.add_stone(50, 38, layer_bit(Layer::LANDSCAPE), static_cast<Layer>(10));
    CHECK(ray(far, 200, 1U << 10) == -1);

    for (const std::uint8_t phasing : {std::uint8_t{1}, std::uint8_t{2}}) {
        CAPTURE(phasing);
        TestWorld enemy = range(50);
        enemy.state.settings.enemy_phasing = static_cast<Phasing>(phasing);
        CHECK((ray(enemy) == 40) == (static_cast<Phasing>(phasing) < Phasing::ENTITIES));
        TestWorld ally = range(50);
        ally.set_alliance(2, 0);
        ally.state.settings.friendly_phasing = static_cast<Phasing>(phasing);
        CHECK((ray(ally) == 40) == (static_cast<Phasing>(phasing) < Phasing::ENTITIES));
    }
}

TEST_CASE("a pellet that hits warns of an explosion there and strikes around it", "[gunfire]") {
    TestWorld world = range(50);
    shoot(world, shotgun());
    // 25 damage at 0 pixels from the hit, reach 25.
    CHECK(world.record(2, 1).health == 75);
    CHECK(world.worm(2, 1).entity.block.speed_x.raw() > 0);
    // From control rules 7 the warning goes to the manager, which passes it on.
    TestWorld later = range(50);
    later.state.setup.control_rules = 7;
    shoot(later, shotgun());
    CHECK(later.record(2, 1).health == 75);
}

TEST_CASE("the landscape stops a pellet when it is nearer than the entity", "[gunfire]") {
    for (const std::int32_t version : {107, 106}) {
        CAPTURE(version);
        TestWorld world = range(50);
        world.state.settings.logic_version = version;
        world.solid(30, 0, 64, 64);
        shoot(world, shotgun(true));
        // The strike at the ground, 20 pixels short of the worm, reaches 25.
        CHECK(world.record(2, 1).health < 100);
        CHECK(world.record(2, 1).health > 75);
    }

    // No ground on the way leaves the entity's hit.
    TestWorld open = range(50);
    shoot(open, shotgun(true));
    CHECK(open.record(2, 1).health == 75);
    // Farther ground leaves the entity's hit.
    TestWorld behind = range(40);
    behind.solid(55, 0, 64, 64);
    shoot(behind, shotgun(true));
    CHECK(behind.record(2, 1).health == 75);
    // Ground alone.
    TestWorld wall = range(200);
    wall.state.world.entities.empty_slot(wall.worm_id(2, 1));
    wall.solid(40, 0, 64, 64);
    const std::uint32_t before = wall.state.data.random.match_random;
    shoot(wall, shotgun(true));
    CHECK(wall.state.data.random.match_random != before);
}

TEST_CASE("a pellet that hits nothing draws twice and throws smoke", "[gunfire]") {
    TestWorld empty = range(250);
    TestWorld same = range(250);
    shoot(empty, shotgun());
    CHECK(empty.record(2, 1).health == 100);

    // One draw for the damage, one for the fan, two for the smoke's place.
    for (int draw = 0; draw < 4; ++draw) {
        draw_match_random(same.state);
    }

    CHECK(empty.state.data.random.match_random == same.state.data.random.match_random);
    // The smoke, of the gun's kind and the pellet's damage, past the range's
    // end (200 pixels on, the fan's turn small) by up to sixteen speeds.
    const std::vector<SmokeThrown> smoke = empty.events.told<SmokeThrown>();
    REQUIRE(smoke.size() == 1);
    CHECK(smoke[0].kind == BlastKind::SHOTGUN);
    CHECK(smoke[0].size == 25);
    CHECK(smoke[0].x >= Fixed::from_int(200));
    CHECK(smoke[0].x <= Fixed::from_int(10 + 200 + 16));
    CHECK(smoke[0].y >= Fixed::from_int(30 - 30));
    CHECK(smoke[0].y <= Fixed::from_int(30 + 30));
}

TEST_CASE("the smoke past a missing pellet's range is pushed on by the two draws", "[gunfire]") {
    TestWorld empty = range(250);
    TestWorld same = range(250);
    shoot(empty, shotgun());
    // Replayed: the damage's draw, the fan's, then down and across. With no
    // fan the pellet flies right at 1.0.
    draw_match_random(same.state);
    draw_match_random(same.state);
    draw_match_random(same.state);  // down: nothing, with no speed down
    const auto across = static_cast<std::int32_t>(draw_match_random(same.state) & 0xFFFFU);
    const std::vector<SmokeThrown> smoke = empty.events.told<SmokeThrown>();
    REQUIRE(smoke.size() == 1);
    CHECK(smoke[0].x == Fixed::from_int(10 + 200) + Fixed::from_raw(16 * across));
    CHECK(smoke[0].y == Fixed::from_int(30));
}

TEST_CASE("each pellet of a fan turns off the aim by its own draw, and its damage varies by another", "[gunfire]") {
    TestWorld world = range(50);
    WeaponDef gun = shotgun(false, 3, 10);
    put_word(gun, 0x60, 50);
    shoot(world, gun);
    CHECK(world.record(2, 1).health < 100);
}

TEST_CASE("a pellet's push is the burst's share of it, and a burst of no length is reported", "[gunfire]") {
    TestWorld half = range(50);
    half.worm(1, 1).block.burst_length = 2;
    shoot(half, shotgun());
    TestWorld whole = range(50);
    shoot(whole, shotgun());
    CHECK(half.worm(2, 1).entity.block.speed_x.raw() < whole.worm(2, 1).entity.block.speed_x.raw());
    TestWorld none = range(50);
    none.worm(1, 1).block.burst_length = 0;
    shoot(none, shotgun());
    CHECK(noted(none.state, "a gun's pellet with no burst length"));

    // From control rules 2 and 8 swinging and jumping worms are struck too.
    for (const std::uint8_t rules : {std::uint8_t{2}, std::uint8_t{8}}) {
        TestWorld world = range(50);
        world.state.setup.control_rules = rules;
        shoot(world, shotgun());
        CHECK(world.record(2, 1).health == 75);
    }
}
