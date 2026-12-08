// SPDX-License-Identifier: GPL-3.0-or-later
// Where an entity is drawn (world/look_ahead.cc): the draw-time advance
// (it for message RENDER) on the look-ahead's copy, and the restore.
#include <world/entities.hh>
#include <world/line.hh>

#include <wh/sim/look_ahead.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

constexpr std::int32_t DOWN = 0x8000;  // a line hanging straight down
constexpr Fixed HALF = Fixed::from_raw(0x8000);

// A one-pixel entity hanging 20 pixels below a solid pixel at (32, 10),
// swinging right at 2 pixels a step, with no air resistance: a stone, or
// worm 1 of team 1.
struct Swinging : TestWorld {
    explicit Swinging(bool worm = false) {
        solid(32, 10, 33, 11);

        if (worm) {
            place_worm(1, 1, 32, 30);
            id = worm_id(1, 1);
        } else {
            id = add_stone(32, 30);
        }

        EntityBase& base = *entity_of(state, id);
        base.block.air_resistance = Fixed::from_int(1);
        base.block.restitution = Fixed::from_int(1);
        base.block.speed_x = px(2);
        REQUIRE(attach_line(state, base, px(32).raw(), px(10).raw(), px(20).raw(), DOWN));
    }

    ObjectId id = NO_OBJECT;

    Ahead ahead(Fixed part = HALF) {
        LookAhead look(state);
        const auto result = look.advance(id, part);
        REQUIRE(result.has_value());
        return result.value();
    }
};

}  // namespace

TEST_CASE("an entity is drawn a part of a step ahead along its speed; the match keeps it where it is", "[look ahead]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(20, 20);
    world.entity(stone).speed_x = px(4);
    world.entity(stone).speed_y = px(2);
    LookAhead look(world.state);
    const auto ahead = look.advance(stone, HALF);
    REQUIRE(ahead.has_value());
    CHECK(ahead.value().entity.block.x == px(22));
    CHECK(ahead.value().entity.block.y == px(21));
    CHECK_FALSE(ahead.value().thrust_lost);
    CHECK(world.entity(stone).x == px(20));
    // The look-ahead's copy is put back too: the same advance again, the
    // same place.
    CHECK(look.advance(stone, HALF).value().entity.block.x == px(22));
    // No part, no move; at most a whole step.
    CHECK(look.advance(stone, Fixed{}).value().entity.block.x == px(20));
    CHECK(look.advance(stone, px(3)).value().entity.block.x == px(24));
    // Only entities are drawn ahead.
    CHECK_FALSE(look.advance(world.root, HALF).has_value());
    CHECK_FALSE(look.advance(NO_OBJECT, HALF).has_value());
}

TEST_CASE("a flying walking shot drawn ahead collides with nothing and feels no forces", "[look ahead]") {
    TestWorld world;
    world.state.world.water.gravity = 0x1000;
    world.state.world.water.water_level = 10;
    const ObjectId stone = world.add_stone(20, 20, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::WATER));
    world.entity(stone).speed_x = px(8);
    world.entity(stone).gravity_scale = Fixed::from_int(1);
    world.solid(23, 20, 24, 21);
    LookAhead look(world.state);
    const EntityBlock block = look.advance(stone, Fixed::from_int(1), true).value().entity.block;
    CHECK(block.x == px(28));
    CHECK(block.speed_y.raw() == 0);
    // Its layers go back with it.
    CHECK(look.advance(stone, Fixed{}, true).value().entity.block.collides_with ==
          (layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::WATER)));
}

TEST_CASE("an entity drawn ahead stops at what is in its way", "[look ahead]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(20, 20);
    world.entity(stone).speed_x = px(8);
    world.solid(23, 20, 24, 21);
    LookAhead look(world.state);
    CHECK(look.advance(stone, Fixed::from_int(1)).value().entity.block.x < px(23));
}

TEST_CASE("under the water a floating entity drawn ahead is slowed and lifted instead of feeling the forces",
          "[look ahead]") {
    for (const std::int32_t water : {10, 30}) {
        CAPTURE(water);
        TestWorld world;
        world.state.world.water.water_level = water;
        world.state.world.water.gravity = 0x1000;
        const ObjectId stone = world.add_stone(20, 20, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::WATER));
        world.entity(stone).speed_x = px(4);
        world.entity(stone).gravity_scale = Fixed::from_int(1);
        world.entity(stone).speed_scale = Fixed::from_int(1);
        LookAhead look(world.state);
        const EntityBlock block = look.advance(stone, HALF).value().entity.block;

        if (water < 20) {
            CHECK(block.speed_x == px(4) * world.entity(stone).buoyancy);
            CHECK(block.speed_y.raw() == 19660);
        } else {
            CHECK(block.speed_x == px(4));
            CHECK(block.speed_y.raw() == 0x1000);
        }
    }

    // Not floating, it feels the forces wherever it is.
    TestWorld dry;
    dry.state.world.water.water_level = 10;
    dry.state.world.water.gravity = 0x1000;
    const ObjectId stone = dry.add_stone(20, 20);
    dry.entity(stone).gravity_scale = Fixed::from_int(1);
    dry.entity(stone).speed_scale = Fixed::from_int(1);
    dry.entity(stone).speed_x = px(4);
    LookAhead look(dry.state);
    CHECK(look.advance(stone, HALF).value().entity.block.speed_y.raw() == 0x1000);
}

TEST_CASE("an entity on a line drawn ahead swings that part of the step; the line goes back", "[look ahead]") {
    Swinging line;
    const Ahead ahead = line.ahead();
    CHECK(ahead.entity.block.x != px(32));
    CHECK(ahead.entity.arc[0].angle_change != DOWN);
    CHECK(ahead.entity.block.angle == static_cast<std::uint32_t>((ahead.entity.arc[0].angle_change + 0x8000) & 0xFFFF));
    CHECK(line.entity(line.id).x == px(32));
    CHECK(entity_of(line.state, line.id)->arc[0].angle_change == DOWN);
    // A line that lost its hold does not swing.
    Swinging loose;
    loose.state.landscape.mask = testing::empty_mask(64, 64);
    CHECK(loose.ahead().entity.block.x == px(32));
}

TEST_CASE("a swing drawn ahead that hits something bounces back, ten walks at most", "[look ahead]") {
    Swinging stuck;
    stuck.solid(31, 29, 34, 30);
    const Ahead ahead = stuck.ahead();
    // Ten bounces, an even number: its speed is back where it was.
    CHECK(ahead.entity.block.speed_x == px(2));
    CHECK(ahead.entity.block.x == px(32));
}

TEST_CASE("from control rules 2 a swing drawn ahead into a swinging worm stops dead", "[look ahead]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool stops;
    };

    for (const Case& test :
         {Case{2, Layer::SWINGING_WORMS, true}, Case{1, Layer::SWINGING_WORMS, false}, Case{2, Layer::MINES, false}}) {
        CAPTURE(test.rules, test.layer);
        Swinging line;
        line.state.setup.control_rules = test.rules;
        line.add_stone(32, 29, layer_bit(Layer::LANDSCAPE), test.layer);
        line.entity(line.id).collides_with |= layer_bit(test.layer);
        const Ahead ahead = line.ahead();
        CHECK((ahead.entity.block.speed_x.raw() == 0) == test.stops);
    }
}

TEST_CASE("a thrusting worm's swing drawn ahead takes its speed again, and under the rope limit loses its thrust",
          "[look ahead]") {
    struct Case {
        std::int32_t version;
        std::int32_t speed;  // pixels a step
        std::int32_t limit;  // the scheme's rope speed limit
        std::int32_t thrusting;
        bool lost;
    };

    for (const Case& test :
         {Case{400, 2, 0x640000, 1, true}, Case{400, 2, 0, 1, false}, Case{400, 2, 0x640000, 0, false},
          Case{44, 2, 0x640000, 1, true}, Case{44, 20, 0x640000, 1, false}}) {
        CAPTURE(test.version, test.speed, test.limit, test.thrusting);
        Swinging line(true);
        line.state.settings.logic_version = test.version;
        line.state.settings.max_rope_speed = test.limit;
        line.worm(1, 1).block.thrusting = test.thrusting;
        line.entity(line.id).speed_x = px(test.speed);
        line.solid(31, 29, 34, 30);
        CHECK(line.ahead().thrust_lost == test.lost);
        // The match keeps its thrust.
        CHECK(line.worm(1, 1).block.thrusting == test.thrusting);
    }
}

TEST_CASE("a worm's swing drawn ahead into a crate leaves it as it is", "[look ahead]") {
    for (const Layer layer : {Layer::CRATES, Layer::UNKNOWN_12}) {
        CAPTURE(layer);
        Swinging line(true);
        line.state.settings.max_rope_speed = 0x640000;
        line.worm(1, 1).block.thrusting = 1;
        line.add_stone(32, 29, layer_bit(Layer::LANDSCAPE), layer);
        line.entity(line.id).collides_with |= layer_bit(layer);
        const Ahead ahead = line.ahead();
        CHECK_FALSE(ahead.thrust_lost);
        CHECK(ahead.entity.block.speed_x == px(2));
    }
}
