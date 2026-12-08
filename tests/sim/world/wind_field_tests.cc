// SPDX-License-Identifier: GPL-3.0-or-later
// The scheme's wind field (world/wind_field.cc): its pull on an entity and
// the forces the physics takes from it.
#include <world/wind_field.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <tuple>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

// A 64-pixel map, its centre at (32, 32), under a field of `delivery` and
// gravity `field_gravity`, the world's gravity 1.0.
TestWorld field_world(WindDelivery delivery, std::int32_t field_gravity) {
    TestWorld world;
    world.state.setup.map_width = 64;
    world.state.setup.map_height = 64;
    world.state.settings.wind_delivery = delivery;
    world.state.settings.field_gravity = field_gravity;
    world.state.world.water.gravity = 0x10000;
    return world;
}

// An entity block at subpixel (x, y), feeling full gravity.
EntityBlock at(std::int32_t x, std::int32_t y) {
    EntityBlock block{};
    block.x = Fixed::from_raw(x);
    block.y = Fixed::from_raw(y);
    block.gravity_scale = Fixed::from_raw(0x10000);
    return block;
}

constexpr std::int32_t CENTRE = 32 * 0x10000;

std::optional<std::int32_t> feel(TestWorld& world, ObjectId id) {
    return feel_field(world.state, id, *entity_of(world.state, id));
}

// What the field's release leaves.
void check_released(const EntityBlock& block, std::uint32_t layers) {
    CHECK(block.collides_with == (layers & 0xBFFC4081U));
    CHECK(block.gravity_scale == Fixed{});
    CHECK(block.wind_scale == Fixed{});
    CHECK(block.speed_scale == Fixed::from_raw(0x10000));
    CHECK(block.speed_x == Fixed{});
    CHECK(block.speed_y == px(60));
}

}  // namespace

TEST_CASE("the plain field pulls down by three quarters of its gravity and the wind pushes across", "[wind field]") {
    for (const WindDelivery delivery : {WindDelivery::NONE, WindDelivery::PLAIN}) {
        TestWorld world = field_world(delivery, 0x10000);
        world.state.world.water.wind = 0x20000;
        EntityBlock block = at(0, 0);
        block.wind_scale = Fixed::from_raw(0x8000);
        block.gravity_scale = Fixed::from_raw(0x8000);
        // 0.75 of 1.0 over three quarters (WA.exe's divisor is 3 * 2^14):
        // a pixel, with the entity's gravity scale at full precision.
        const FieldPull full = field_pull(world.state, block, true);
        CHECK(full.x == 0x10000);
        CHECK(full.y == 0x8000);
        CHECK(full.kind == (delivery == WindDelivery::NONE ? FieldPullKind::NONE : FieldPullKind::PLAIN));
        CHECK(full.pulled);
        CHECK(field_pull(world.state, block, false).y == 0x10000);
    }
}

TEST_CASE("from delivery 2 the field pulls toward the map's centre", "[wind field]") {
    TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
    // 30 pixels across and 40 up from the centre: 50 away.
    const FieldPull pull = field_pull(world.state, at(CENTRE + px(30).raw(), CENTRE + px(40).raw()), true);
    CHECK(pull.x == -19660);  // half a pixel times -0.6, toward zero
    CHECK(pull.y == -26214);  // times -0.8
    CHECK(pull.distance == 50.0F * 0x10000);
    CHECK(pull.kind == FieldPullKind::PULLS);
    // The wind still pushes across, its raw product a 32-bit one added
    // before the shift: 1/256 of a pixel adds 256, and 1.0 at half its push
    // wraps to -0.5 of a pixel.
    world.state.world.water.wind = 0x100;
    EntityBlock windy = at(CENTRE + px(30).raw(), CENTRE + px(40).raw());
    windy.wind_scale = Fixed::from_raw(0x10000);
    CHECK(field_pull(world.state, windy, true).x == -19404);
    world.state.world.water.wind = 0x10000;
    windy.wind_scale = Fixed::from_raw(0x8000);
    CHECK(field_pull(world.state, windy, true).x == -52428);
    // The entity's gravity scale scales the pull.
    EntityBlock light = at(CENTRE + px(30).raw(), CENTRE + px(40).raw());
    light.gravity_scale = Fixed::from_raw(0x8000);
    CHECK(field_pull(world.state, light, true).y == -13107);
}

TEST_CASE("at delivery 3 the pull falls off with the distance", "[wind field]") {
    TestWorld world = field_world(WindDelivery::RADIAL_BY_DISTANCE, 0x8000);
    // 2^31 over 50 pixels: 655, then 0.6 and 0.8 of it.
    const FieldPull pull = field_pull(world.state, at(CENTRE - px(30).raw(), CENTRE - px(40).raw()), true);
    CHECK(pull.x == 393);
    CHECK(pull.y == 524);
}

TEST_CASE("a field of no gravity, or a pushing one, answers 2", "[wind field]") {
    for (const std::int32_t gravity : {0, -0x8000}) {
        TestWorld world = field_world(WindDelivery::RADIAL, gravity);
        CHECK(field_pull(world.state, at(CENTRE + px(30).raw(), CENTRE), true).kind == FieldPullKind::PUSHES);
    }
}

TEST_CASE("under the pixel bug the field's quotients are kept as floats", "[wind field]") {
    // 2^15 * (2^25 + 3) over one pixel is 16777217.5: a float rounds it to
    // 16777218 before it is cut to an integer.
    for (const bool pixel_bug : {false, true}) {
        TestWorld world = field_world(WindDelivery::RADIAL_BY_DISTANCE, 33554435);
        world.state.world.water.gravity = 32768;
        world.state.settings.pixel_bug = pixel_bug;
        const FieldPull pull = field_pull(world.state, at(CENTRE + 0x10000, CENTRE), true);
        CHECK(pull.x == (pixel_bug ? -16777218 : -16777217));
    }
}

TEST_CASE("outside emulation bucket 10 the distance is a float", "[wind field]") {
    // A pull of 2^30 one pixel across and one up: the distance is 2^16 times
    // the square root of two, which a float takes a little short.
    for (const std::int8_t mode : {std::int8_t{0}, std::int8_t{10}}) {
        TestWorld world = field_world(WindDelivery::RADIAL, 0x40000000);
        world.state.settings.emulation_bucket = mode;
        const FieldPull pull = field_pull(world.state, at(CENTRE + 0x10000, CENTRE + 0x10000), true);
        CHECK(pull.x == (mode == 10 ? -759250124 : -759250137));
        CHECK(pull.distance == 0x1.6a09e6p+16F);
    }
}

TEST_CASE("at the field's centre no pull is written", "[wind field]") {
    for (const bool pushes : {false, true}) {
        TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
        world.state.settings.centre_pushes = pushes;
        const FieldPull pull = field_pull(world.state, at(CENTRE, CENTRE), true);
        CHECK_FALSE(pull.pulled);
        CHECK(pull.distance == 0.0F);
        CHECK(pull.kind == (pushes ? FieldPullKind::PUSHES : FieldPullKind::PULLS));
    }
}

TEST_CASE("past 2^31.5 subpixels the distance is a NaN and every quotient the least int64", "[wind field]") {
    constexpr std::int32_t FAR = std::numeric_limits<std::int32_t>::min();

    for (const WindDelivery delivery : {WindDelivery::RADIAL, WindDelivery::RADIAL_BY_DISTANCE}) {
        TestWorld world = field_world(delivery, 0x8000);
        // The least int64 times the gravity scale wraps to 0; only the
        // wind's push is left: 1.0 at half its push, -0.5 of a pixel.
        world.state.world.water.wind = 0x10000;
        EntityBlock windy = at(FAR, FAR);
        windy.wind_scale = Fixed::from_raw(0x8000);
        const FieldPull pull = field_pull(world.state, windy, true);
        CHECK(pull.pulled);
        CHECK(std::isnan(pull.distance));
        CHECK(pull.x == -32768);
        CHECK(pull.y == 0);
        CHECK(pull.kind == FieldPullKind::PULLS);
        CHECK(world.state.unported.parts.empty());
    }
}

TEST_CASE("the radial field lets go of an entity past 2^31.5 subpixels", "[wind field]") {
    // From either side of the reach test, which a NaN distance does not pass.
    for (const std::int32_t gravity : {0x8000, -0x8000}) {
        TestWorld world = field_world(WindDelivery::RADIAL, gravity);
        const ObjectId stone = world.add_stone(0, 0);
        world.entity(stone).x = Fixed::from_raw(std::numeric_limits<std::int32_t>::min());
        world.entity(stone).y = Fixed::from_raw(std::numeric_limits<std::int32_t>::min());
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK(world.entity(stone).speed_y == px(60));
    }
}

TEST_CASE("a plain field that pulls down stands in for the world's gravity", "[wind field]") {
    TestWorld world = field_world(WindDelivery::PLAIN, 0x10000);
    const ObjectId stone = world.add_stone(10, 10);
    CHECK(feel(world, stone) == 0x10000);
}

TEST_CASE("a plain field that pushes up lets go of what is past its reach", "[wind field]") {
    SECTION("an entity that does not hit the landscape") {
        TestWorld world = field_world(WindDelivery::PLAIN, -0x10000);
        const std::uint32_t layers = layer_bit(Layer::WATER) | layer_bit(Layer::MINES);
        const ObjectId stone = world.add_stone(10, 10, layers);
        world.entity(stone).speed_x = px(3);
        CHECK_FALSE(feel(world, stone).has_value());
        check_released(world.entity(stone), layers);
    }

    SECTION("an entity higher than 1000 pixels above the map, or twice its height") {
        for (const auto& [height, y, released] : {std::tuple{64, -999, false}, std::tuple{64, -1000, true},
                                                  std::tuple{600, -1199, false}, std::tuple{600, -1200, true}}) {
            CAPTURE(height, y);
            TestWorld world = field_world(WindDelivery::PLAIN, -0x10000);
            world.state.setup.map_height = height;
            const ObjectId stone = world.add_stone(10, 10);
            world.entity(stone).y = px(y);
            const std::optional<std::int32_t> gravity = feel(world, stone);
            CHECK(gravity.has_value() == !released);

            if (gravity) {
                CHECK(*gravity == -0x10000);
            }
        }
    }
}

TEST_CASE("a plain field of no gravity only slows the entity down", "[wind field]") {
    // A speed of -0.5 subpixels after the scaling: divided it is 0 and the
    // entity stops; above emulation bucket 10 the test takes it shifted down, -1,
    // and the entity keeps moving.
    for (const std::int8_t mode : {std::int8_t{0}, std::int8_t{20}}) {
        TestWorld world = field_world(WindDelivery::PLAIN, 0);
        world.state.world.water.gravity = 0;
        world.state.settings.emulation_bucket = mode;
        world.state.world.settling.settle_below = Fixed::from_raw(1);
        const ObjectId stone = world.add_stone(10, 10);
        EntityBlock& block = world.entity(stone);
        block.speed_x = Fixed::from_raw(-1);
        block.speed_y = px(0);
        block.speed_scale = Fixed::from_raw(0x8000);
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK(block.speed_x == Fixed{});
        CHECK(block.accelerated == (mode == 20 ? 1 : 0));
    }
}

TEST_CASE("slowed by a plain field of no gravity, a fast entity keeps the scaled speed", "[wind field]") {
    for (const std::int8_t mode : {std::int8_t{0}, std::int8_t{20}}) {
        TestWorld world = field_world(WindDelivery::PLAIN, 0);
        world.state.world.water.gravity = 0;
        world.state.settings.emulation_bucket = mode;
        world.state.world.settling.settle_below = px(1);
        const ObjectId stone = world.add_stone(10, 10);
        EntityBlock& block = world.entity(stone);
        block.speed_x = px(-4);
        block.speed_y = px(2);
        block.speed_scale = Fixed::from_raw(0x8000);
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK(block.speed_x == px(-2));
        CHECK(block.speed_y == px(1));
        CHECK(block.accelerated == 1);
    }
}

TEST_CASE("the radial field lets go of an entity that does not hit the landscape", "[wind field]") {
    TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
    const ObjectId stone = world.add_stone(32, 10, layer_bit(Layer::MINES));
    CHECK_FALSE(feel(world, stone).has_value());
    check_released(world.entity(stone), layer_bit(Layer::MINES));
}

TEST_CASE("the radial field pulls a free entity and scales its speed", "[wind field]") {
    TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
    // 22 pixels above the centre: pulled down half a pixel.
    const ObjectId stone = world.add_stone(32, 10);
    EntityBlock& block = world.entity(stone);
    block.speed_x = px(2);
    block.speed_scale = Fixed::from_raw(0x8000);
    block.gravity_scale = Fixed::from_raw(0x10000);
    CHECK_FALSE(feel(world, stone).has_value());
    // The gravestone, pulled in, keeps at least 0xFF7C of its speed.
    CHECK(block.speed_scale == Fixed::from_raw(0xFF7C));
    CHECK(block.speed_y == Fixed::from_raw(0x7FBE));
    CHECK(block.speed_x == Fixed::from_raw(0x1FEF8));
    CHECK(block.accelerated == 1);
}

TEST_CASE("pulled in, only the resting kinds and worms keep at least 0xFF7C of their speed", "[wind field]") {
    // An arrow is none of them.
    TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
    Arrow arrow{};
    arrow.entity.block = new_entity_block(world.state, Layer::GRAVESTONES, testing::PIXEL_SHAPE);
    arrow.entity.block.collides_with = layer_bit(Layer::LANDSCAPE);
    arrow.entity.block.x = px(32);
    arrow.entity.block.y = px(10);
    arrow.entity.block.speed_scale = Fixed::from_raw(0x8000);
    const ObjectId id = world.state.objects.add(world.root, std::move(arrow));
    world.state.world.entities.append(id);
    CHECK_FALSE(feel(world, id).has_value());
    CHECK(world.entity(id).speed_scale == Fixed::from_raw(0x8000));
    // Nor is an entity the match does not hold.
    EntityBase loose{};
    loose.block = world.entity(world.add_stone(32, 10));
    loose.block.speed_scale = Fixed::from_raw(0x8000);
    CHECK_FALSE(feel_field(world.state, ObjectId{0x7FFF}, loose).has_value());
    CHECK(loose.block.speed_scale == Fixed::from_raw(0x8000));
}

TEST_CASE("pushed out, the entity keeps its own speed scale", "[wind field]") {
    TestWorld world = field_world(WindDelivery::RADIAL, -0x8000);
    const ObjectId stone = world.add_stone(32, 10);
    EntityBlock& block = world.entity(stone);
    block.speed_scale = Fixed::from_raw(0x8000);
    block.gravity_scale = Fixed::from_raw(0x10000);
    CHECK_FALSE(feel(world, stone).has_value());
    CHECK(block.speed_scale == Fixed::from_raw(0x8000));
    CHECK(block.speed_y == Fixed::from_raw(-0x4000));
}

TEST_CASE("the radial field gives a worm the scheme's bounce, and every entity the lesser bounce", "[wind field]") {
    TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
    world.state.settings.bounce = 0x6000;
    EntityBlock& worm = world.place_worm(1, 1, 32, 10);
    worm.bounce_x = px(1);
    const ObjectId stone = world.add_stone(30, 10);
    world.entity(stone).bounce_x = Fixed::from_raw(0x9000);
    world.entity(stone).bounce_y = Fixed::from_raw(0x5000);
    CHECK_FALSE(feel(world, world.worm_id(1, 1)).has_value());
    CHECK_FALSE(feel(world, stone).has_value());
    CHECK(worm.bounce_x == Fixed::from_raw(0x6000));
    CHECK(worm.bounce_y == Fixed::from_raw(0x6000));
    CHECK(world.entity(stone).bounce_x == Fixed::from_raw(0x5000));
    CHECK(world.entity(stone).bounce_y == Fixed::from_raw(0x5000));
    world.entity(stone).bounce_x = Fixed::from_raw(0x4000);
    CHECK_FALSE(feel(world, stone).has_value());
    CHECK(world.entity(stone).bounce_y == Fixed::from_raw(0x4000));
}

TEST_CASE("within 15 pixels of the centre the radial field lets go", "[wind field]") {
    for (const auto& [y, released] : {std::pair{18, true}, std::pair{17, false}}) {
        TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
        EntityBlock& worm = world.place_worm(1, 1, 32, y);
        worm.projectile_physics = 1;
        CHECK_FALSE(feel(world, world.worm_id(1, 1)).has_value());
        CHECK((worm.speed_y == px(60)) == released);
        CHECK((worm.projectile_physics == 0) == released);
    }
}

TEST_CASE("a pushing field lets go beyond half the map's diagonal in pixels plus 1000 pixels", "[wind field]") {
    // 64 by 64: half the diagonal is 45 below emulation bucket 10, the diagonal over
    // the square root of two, 64, from it. The distance is a float: 65536048.
    for (const auto& [mode, released] : {std::pair{std::int8_t{0}, true}, std::pair{std::int8_t{20}, false}}) {
        TestWorld world = field_world(WindDelivery::RADIAL, -0x8000);
        world.state.settings.emulation_bucket = mode;
        const ObjectId stone = world.add_stone(0, 0);
        world.entity(stone).x = Fixed::from_raw(CENTRE + 65536050);
        world.entity(stone).y = Fixed::from_raw(CENTRE);
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK((world.entity(stone).speed_y == px(60)) == released);
    }
}

TEST_CASE("the radial field's pull stops at what the entity rests on, which rubs its speed", "[wind field]") {
    SECTION("pulled onto the ground the entity slides on, rubbed") {
        for (const auto& [speed, kept] : {std::pair{4, 2}, std::pair{2, 0}}) {
            TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
            world.state.world.settling.damp_below = px(2);
            world.solid(32, 11, 33, 12);
            const ObjectId stone = world.add_stone(32, 10);
            EntityBlock& block = world.entity(stone);
            block.speed_x = px(speed);
            block.friction = Fixed::from_raw(0x8000);
            block.speed_scale = Fixed::from_raw(0x10000);
            CHECK_FALSE(feel(world, stone).has_value());
            CHECK(block.speed_y == Fixed{});
            CHECK(block.speed_x == px(kept));
            CHECK(block.accelerated == 0);
        }
    }

    SECTION("pulled into a wall the entity slides along it, rubbed") {
        TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
        world.solid(11, 32, 12, 33);
        const ObjectId stone = world.add_stone(10, 32);
        EntityBlock& block = world.entity(stone);
        block.speed_y = px(4);
        block.friction = Fixed::from_raw(0x8000);
        block.speed_scale = Fixed::from_raw(0x10000);
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK(block.speed_x == Fixed{});
        CHECK(block.speed_y == px(2));
    }

    SECTION("an entity still moving off the wall is not rubbed along it") {
        TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
        world.solid(11, 32, 12, 33);
        const ObjectId stone = world.add_stone(10, 32);
        EntityBlock& block = world.entity(stone);
        block.speed_x = px(-1);
        block.speed_y = px(4);
        block.friction = Fixed::from_raw(0x8000);
        block.speed_scale = Fixed::from_raw(0x10000);
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK(block.speed_x == px(-1));
        CHECK(block.speed_y == px(4));
    }

    SECTION("an entity still moving along the ground is not rubbed across") {
        TestWorld world = field_world(WindDelivery::RADIAL, 0x8000);
        world.solid(32, 11, 33, 12);
        const ObjectId stone = world.add_stone(32, 10);
        EntityBlock& block = world.entity(stone);
        block.speed_x = px(4);
        block.speed_y = px(-1);
        block.friction = Fixed::from_raw(0x8000);
        block.speed_scale = Fixed::from_raw(0x10000);
        CHECK_FALSE(feel(world, stone).has_value());
        CHECK(block.speed_x == px(4));
        CHECK(block.speed_y == px(-1));
    }
}
