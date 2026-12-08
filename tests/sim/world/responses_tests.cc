// SPDX-License-Identifier: GPL-3.0-or-later
// The base entity's collision responses: the momentum trade
// of a hit, the bounce, the step past a wall, the arc's hit and the impulse.
// Gravestones keep the base entity's responses; worms come in where the rules
// single them out.
#include <world/collision.hh>
#include <world/entities.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;

namespace {

std::int32_t respond(TestWorld& world, ObjectId receiver, ObjectId moving, HitSide direction) {
    std::int32_t result = -1;
    world.with_delivery(
        [&](MatchDelivery& delivery) { result = respond_to_hit(delivery, receiver, moving, direction); });
    return result;
}

bool confirm(TestWorld& world, ObjectId self, ObjectId other, HitSide direction) {
    bool result = false;
    world.with_delivery([&](MatchDelivery& delivery) { result = confirm_hit(delivery, self, other, direction); });
    return result;
}

void arc(TestWorld& world, ObjectId self, ObjectId other) {
    world.with_delivery([&](MatchDelivery& delivery) { arc_hit(delivery, self, other); });
}

bool kick(TestWorld& world, ObjectId self, std::int32_t dx, std::int32_t dy, std::int32_t spin) {
    bool applied = false;
    world.with_delivery([&](MatchDelivery& delivery) { applied = impulse(delivery, self, dx, dy, spin); });
    return applied;
}

constexpr std::string_view MASS_FAULT = "a division WA.exe faults on (an entity's mass)";

// An entity at pixel (10, 20) moving right at 2 pixels a frame toward a
// wall at (11, 20), stepping past walls, from logic version 500. Across a hit
// it keeps all its speed (friction 1), and a bounce keeps half.
struct Wall : TestWorld {
    ObjectId mover = NO_OBJECT;

    explicit Wall(std::uint32_t collides_with = layer_bit(Layer::LANDSCAPE)) {
        state.settings.logic_version = 500;
        solid(11, 20, 12, 21);
        mover = add_stone(10, 20, collides_with);
        EntityBlock& block = entity(mover);
        block.speed_x = Fixed::from_int(2);
        block.steps_past_walls = 1;
        block.friction = Fixed::from_int(1);
        block.bounce_x = Fixed::from_raw(0x8000);
    }

    EntityBlock& block() { return entity(mover); }
};

}  // namespace

TEST_CASE("a hit by something that is not an entity is not taken", "[responses]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.entity(stone).speed_y = Fixed::from_int(1);
    CHECK(respond(world, stone, ObjectId{999}, HitSide::DOWN) == 0);
    CHECK(world.entity(stone).speed_y == Fixed::from_int(1));
}

TEST_CASE("hit from above or below, two entities trade half their difference in momentum", "[responses]") {
    TestWorld world;
    world.state.world.settling.damp_below = Fixed::from_raw(0x8000);
    world.state.world.settling.settle_below = Fixed::from_int(1);
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(5, 6);
    world.entity(moving).speed_x = Fixed::from_int(2);
    world.entity(moving).speed_y = Fixed::from_int(4);
    world.entity(hit).friction = Fixed::from_raw(0x8000);
    CHECK(respond(world, hit, moving, HitSide::DOWN) == 1);
    // Across the hit the mover keeps the receiver's friction of its speed.
    CHECK(world.entity(moving).speed_x == Fixed::from_int(1));
    // Along it, half of the 4 between them goes over.
    CHECK(world.entity(moving).speed_y == Fixed::from_int(2));
    CHECK(world.entity(hit).speed_y == Fixed::from_int(2));
    CHECK(world.entity(hit).speed_x == Fixed());
}

TEST_CASE("a mover no faster than the receiver the same way keeps its speed along the hit", "[responses]") {
    TestWorld world;
    world.state.world.settling.damp_below = Fixed::from_raw(0x18000);
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(5, 4);
    world.entity(moving).speed_x = Fixed::from_int(2);
    world.entity(moving).speed_y = Fixed::from_int(-1);
    world.entity(hit).speed_y = Fixed::from_int(-2);
    world.entity(hit).friction = Fixed::from_raw(0x8000);
    CHECK(respond(world, hit, moving, HitSide::UP) == 1);
    // The 1 left across the hit is below the damping threshold of 1.5.
    CHECK(world.entity(moving).speed_x == Fixed());
    CHECK(world.entity(moving).speed_y == Fixed::from_int(-1));
    CHECK(world.entity(hit).speed_y == Fixed::from_int(-2));
}

TEST_CASE("a faster mover the same way trades too, and a small difference goes over whole", "[responses]") {
    TestWorld world;
    world.state.world.settling.damp_below = Fixed::from_raw(0x8000);
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(5, 4);
    world.entity(moving).speed_y = Fixed::from_int(-3);
    world.entity(hit).speed_y = Fixed::from_int(-1);
    CHECK(respond(world, hit, moving, HitSide::UP) == 1);
    CHECK(world.entity(moving).speed_y == Fixed::from_int(-2));
    CHECK(world.entity(hit).speed_y == Fixed::from_int(-2));
    // A difference below the threshold of half a pixel is not halved.
    world.entity(moving).speed_y = Fixed::from_raw(0x100);
    world.entity(hit).speed_y = Fixed();
    CHECK(respond(world, hit, moving, HitSide::DOWN) == 1);
    CHECK(world.entity(moving).speed_y == Fixed());
    CHECK(world.entity(hit).speed_y == Fixed::from_raw(0x100));
}

TEST_CASE("a side hit trades along x, each entity by its own mass", "[responses]") {
    TestWorld world;
    world.state.world.settling.damp_below = Fixed::from_raw(0x8000);
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(6, 5);
    world.entity(moving).speed_x = Fixed::from_int(3);
    world.entity(moving).speed_y = Fixed::from_int(1);
    world.entity(hit).speed_x = Fixed::from_int(-1);
    world.entity(hit).mass = Fixed::from_int(2);
    world.entity(hit).friction = Fixed::from_raw(0x8000);
    CHECK(respond(world, hit, moving, HitSide::LEFT) == 1);
    // The momenta are 3 and -2: half of the 5 between them, 2.5, goes over,
    // which the receiver divides by its mass of 2.
    CHECK(world.entity(moving).speed_x == Fixed::from_raw(0x8000));
    CHECK(world.entity(hit).speed_x == Fixed::from_raw(0x4000));
    // Half a pixel across is not below the threshold of half a pixel.
    CHECK(world.entity(moving).speed_y == Fixed::from_raw(0x8000));

    // A faster mover the same way trades too.
    world.entity(moving).speed_x = Fixed::from_int(3);
    world.entity(moving).speed_y = Fixed();
    world.entity(hit).speed_x = Fixed::from_int(1);
    world.entity(hit).mass = Fixed::from_int(1);
    CHECK(respond(world, hit, moving, HitSide::RIGHT) == 1);
    CHECK(world.entity(moving).speed_x == Fixed::from_int(2));
    CHECK(world.entity(hit).speed_x == Fixed::from_int(2));

    // A difference below the threshold goes over whole.
    world.entity(moving).speed_x = Fixed::from_raw(0x100);
    world.entity(hit).speed_x = Fixed();
    CHECK(respond(world, hit, moving, HitSide::RIGHT) == 1);
    CHECK(world.entity(moving).speed_x == Fixed());
    CHECK(world.entity(hit).speed_x == Fixed::from_raw(0x100));
}

TEST_CASE("after a hit, from any side or none, a speed too small to matter stops", "[responses]") {
    TestWorld world;
    world.state.world.settling.settle_below = Fixed::from_int(1);
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(6, 5);
    world.entity(moving).speed_x = Fixed::from_raw(0x100);
    world.entity(hit).speed_y = Fixed::from_raw(0x200);
    CHECK(respond(world, hit, moving, HitSide::NONE) == 1);
    CHECK(world.entity(moving).speed_x == Fixed());
    CHECK(world.entity(hit).speed_y == Fixed());
    // |x| + |y| of a pixel or more is kept.
    world.entity(moving).speed_x = Fixed::from_raw(0x8000);
    world.entity(moving).speed_y = Fixed::from_raw(-0x8000);
    world.entity(hit).speed_y = Fixed::from_int(3);
    CHECK(respond(world, hit, moving, HitSide::NONE) == 1);
    CHECK(world.entity(moving).speed_x == Fixed::from_raw(0x8000));
    CHECK(world.entity(hit).speed_y == Fixed::from_int(3));
}

TEST_CASE("a bounce too slow to matter stops the entity and what it hit", "[responses]") {
    TestWorld world;
    world.state.settings.emulation_bucket = 5;
    world.state.world.settling.settle_below = Fixed::from_int(1);
    const ObjectId stone = world.add_stone(10, 20);
    world.entity(stone).speed_x = Fixed::from_raw(0x100);
    world.entity(stone).bounce_x = Fixed::from_raw(0x8000);
    world.entity(world.landscape).speed_y = Fixed::from_raw(0x100);
    CHECK(confirm(world, stone, world.landscape, HitSide::RIGHT));
    CHECK(world.entity(stone).speed_x == Fixed());
    CHECK(world.entity(world.landscape).speed_y == Fixed());
}

TEST_CASE("a massless entity is the fault WA.exe would stop on", "[responses]") {
    TestWorld world;
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(6, 5);
    world.entity(moving).speed_x = Fixed::from_int(2);
    world.entity(hit).mass = Fixed();
    CHECK(respond(world, hit, moving, HitSide::RIGHT) == 1);
    CHECK(noted(world.state, MASS_FAULT));
    // The receiver's share of the trade is lost; the mover's goes.
    CHECK(world.entity(hit).speed_x == Fixed());
    CHECK(world.entity(moving).speed_x == Fixed::from_int(1));
}

TEST_CASE("a plain entity bounces off what does not take the hit", "[responses]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 20);
    EntityBlock& entity = world.entity(stone);
    entity.speed_x = Fixed::from_int(2);
    entity.speed_y = Fixed::from_int(1);
    entity.bounce_x = Fixed::from_raw(0x8000);
    entity.friction = Fixed::from_raw(0x8000);
    CHECK(confirm(world, stone, world.landscape, HitSide::RIGHT));
    CHECK(entity.speed_x == Fixed::from_int(-1));
    CHECK(entity.speed_y == Fixed::from_raw(0x8000));
    CHECK(world.state.unported.parts.empty());

    // Off what is not an entity, only the bouncer moves.
    CHECK(confirm(world, stone, world.teams[0], HitSide::RIGHT));
    CHECK(entity.speed_x == Fixed::from_raw(0x8000));
}

TEST_CASE("an entity that takes the hit spares the mover its bounce", "[responses]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 20);
    const ObjectId other = world.add_stone(11, 20);
    world.entity(stone).speed_x = Fixed::from_int(2);
    world.entity(stone).bounce_x = Fixed::from_raw(0x8000);
    CHECK(confirm(world, stone, other, HitSide::RIGHT));
    CHECK(world.entity(stone).speed_x == Fixed::from_int(1));
    CHECK(world.entity(other).speed_x == Fixed::from_int(1));
}

TEST_CASE("in emulation buckets 3 to 9 a plain entity's hit goes to the other, else the pair settles", "[responses]") {
    TestWorld world;
    world.state.settings.emulation_bucket = 5;
    const ObjectId bouncing = world.add_stone(10, 20);
    const ObjectId trading = world.add_stone(20, 20);
    const ObjectId other = world.add_stone(21, 20);
    for (const ObjectId stone : {bouncing, trading}) {
        world.entity(stone).speed_x = Fixed::from_int(2);
        world.entity(stone).bounce_x = Fixed::from_raw(0x8000);
    }

    CHECK(confirm(world, bouncing, world.landscape, HitSide::RIGHT));
    CHECK(world.state.unported.parts.empty());
    CHECK(world.entity(bouncing).speed_x == Fixed::from_int(-1));
    CHECK(confirm(world, trading, other, HitSide::RIGHT));
    CHECK(world.entity(trading).speed_x == Fixed::from_int(1));
    CHECK(world.entity(other).speed_x == Fixed::from_int(1));
}

TEST_CASE("in emulation buckets 3 to 9 the landscape's entity takes the path that weighs the field's forces",
          "[responses]") {
    // The plain entities' path leaves the forces alone; this one fills
    // them, so the scheme's wind push reaches the entity, and outside modes
    // 10 to 34 the other still gets the hit: the pair trades.
    TestWorld world;
    world.state.settings.emulation_bucket = 5;
    world.state.settings.wind_push = 0x1000;
    const ObjectId other = world.add_stone(21, 20);
    EntityBlock& land = world.entity(world.landscape);
    land.speed_x = Fixed::from_int(2);
    land.bounce_x = Fixed::from_raw(0x8000);
    land.mass = Fixed::from_int(1);
    CHECK(confirm(world, world.landscape, other, HitSide::RIGHT));
    CHECK(world.state.unported.parts.empty());
    CHECK(land.wind_scale == Fixed::from_raw(0x1000));
    CHECK(land.speed_x == Fixed::from_int(1));
    CHECK(world.entity(other).speed_x == Fixed::from_int(1));
}

TEST_CASE("in emulation buckets 10 to 34 a hit the other takes ends there, and the rest bounce", "[responses]") {
    TestWorld world;
    world.state.settings.emulation_bucket = 20;
    const ObjectId bouncing = world.add_stone(10, 20);
    const ObjectId trading = world.add_stone(20, 20);
    const ObjectId other = world.add_stone(21, 20);
    for (const ObjectId stone : {bouncing, trading}) {
        world.entity(stone).speed_x = Fixed::from_int(2);
        world.entity(stone).bounce_x = Fixed::from_raw(0x8000);
    }

    CHECK(confirm(world, trading, other, HitSide::RIGHT));
    // One trade: the hit was taken.
    CHECK(world.entity(trading).speed_x == Fixed::from_int(1));
    CHECK(world.entity(other).speed_x == Fixed::from_int(1));
    CHECK(confirm(world, bouncing, world.landscape, HitSide::RIGHT));
    CHECK(world.entity(bouncing).speed_x == Fixed::from_int(-1));
    CHECK(world.state.unported.parts.empty());
}

namespace {

// A stone falling at `speed` pixels a frame onto the landscape under the
// scheme's bounce, keeping half its speed across a hit, with the field's
// gravity and the world's both 1.0, so its pull is `pull` down.
struct BounceFloor : TestWorld {
    ObjectId stone;

    BounceFloor(std::int32_t speed, std::int32_t pull) : stone(add_stone(10, 20)) {
        state.settings.bounce = 3;
        state.settings.field_gravity = 0x10000;
        state.world.water.gravity = 0x10000;
        EntityBlock& block = entity(stone);
        block.speed_y = Fixed::from_int(speed);
        block.bounce_y = Fixed::from_raw(0x8000);
        block.gravity_scale = Fixed::from_raw(pull);
    }

    bool hit() { return confirm(*this, stone, landscape, HitSide::DOWN); }
};

}  // namespace

TEST_CASE("under the scheme's bounce a pull with the fall keeps the entity from bouncing", "[responses]") {
    // Three quarters of the field's gravity, three quarters again of 0x10000:
    // the pull is 1.0, enough against 1 pixel a frame with half bounce.
    BounceFloor floor(1, 0x10000);
    CHECK(floor.hit());
    CHECK(floor.entity(floor.stone).speed_y == Fixed{});
    // The bounce comes back after the hit.
    CHECK(floor.entity(floor.stone).bounce_y == Fixed::from_raw(0x8000));
    CHECK(floor.state.unported.parts.empty());
}

TEST_CASE("under the scheme's bounce a weak pull or one against the speed leaves the bounce", "[responses]") {
    SECTION("weak") {
        // A pull of 0.25 at 1.5 against 4 pixels at 0.5: the bounce wins.
        BounceFloor floor(4, 0x4000);
        CHECK(floor.hit());
        CHECK(floor.entity(floor.stone).speed_y == Fixed::from_int(-2));
    }

    SECTION("against") {
        BounceFloor floor(-2, 0x10000);
        CHECK(floor.hit());
        CHECK(floor.entity(floor.stone).speed_y == Fixed::from_int(1));
    }

    SECTION("no pull") {
        BounceFloor floor(2, 0);
        CHECK(floor.hit());
        CHECK(floor.entity(floor.stone).speed_y == Fixed::from_int(-1));
    }

    SECTION("no bounce to take") {
        BounceFloor floor(2, 0x10000);
        floor.entity(floor.stone).bounce_y = Fixed::from_int(1);
        CHECK(floor.hit());
        CHECK(floor.entity(floor.stone).speed_y == Fixed::from_int(-2));
    }

    SECTION("no speed") {
        BounceFloor floor(0, 0x10000);
        CHECK(floor.hit());
        CHECK(floor.entity(floor.stone).speed_y == Fixed{});
    }
}

TEST_CASE("the field's gravity rounds its three quarters as WA.exe does", "[responses]") {
    // A negative field: -0x10000 less a quarter rounded toward minus
    // infinity is -0xC000, pulling up.
    BounceFloor floor(-1, 0x10000);
    floor.state.settings.field_gravity = -0x10000;
    CHECK(floor.hit());
    CHECK(floor.entity(floor.stone).speed_y == Fixed{});
}

TEST_CASE("under the scheme's bounce the wind keeps the entity off a wall it blows at", "[responses]") {
    for (const auto& [direction, mode] : {std::pair{HitSide::LEFT, 0}, std::pair{HitSide::RIGHT, 35}}) {
        INFO(std::to_underlying(direction) << " " << mode);
        TestWorld world;
        world.state.settings.bounce = 3;
        world.state.settings.emulation_bucket = static_cast<std::int8_t>(mode);
        world.state.world.water.wind = 0x20000;
        const ObjectId stone = world.add_stone(10, 20);
        EntityBlock& block = world.entity(stone);
        block.speed_x = Fixed::from_int(1);
        block.bounce_x = Fixed::from_raw(0x8000);
        block.wind_scale = Fixed::from_int(1);
        CHECK(confirm(world, stone, world.landscape, direction));
        CHECK(block.speed_x == Fixed{});
        CHECK(block.bounce_x == Fixed::from_raw(0x8000));
    }

    SECTION("a calm leaves the bounce") {
        TestWorld world;
        world.state.settings.bounce = 3;
        const ObjectId stone = world.add_stone(10, 20);
        EntityBlock& block = world.entity(stone);
        block.speed_x = Fixed::from_int(2);
        block.bounce_x = Fixed::from_raw(0x8000);
        CHECK(confirm(world, stone, world.landscape, HitSide::LEFT));
        CHECK(block.speed_x == Fixed::from_int(-1));
    }
}

TEST_CASE("under the scheme's bounce a light wind leaves the bounce off a wall", "[responses]") {
    TestWorld world;
    world.state.settings.bounce = 3;
    world.state.world.water.wind = 0x4000;
    const ObjectId stone = world.add_stone(10, 20);
    EntityBlock& block = world.entity(stone);
    block.speed_x = Fixed::from_int(4);
    block.bounce_x = Fixed::from_raw(0x8000);
    block.wind_scale = Fixed::from_int(1);
    CHECK(confirm(world, stone, world.landscape, HitSide::LEFT));
    CHECK(block.speed_x == Fixed::from_int(-2));
}

TEST_CASE("under the scheme's bounce an entity that takes the hit trades the speed", "[responses]") {
    TestWorld world;
    world.state.settings.bounce = 3;
    const ObjectId moving = world.add_stone(20, 20);
    const ObjectId other = world.add_stone(21, 20);
    world.entity(moving).speed_x = Fixed::from_int(2);
    world.entity(moving).bounce_x = Fixed::from_raw(0x8000);
    CHECK(confirm(world, moving, other, HitSide::RIGHT));
    CHECK(world.entity(moving).speed_x == Fixed::from_int(1));
    CHECK(world.entity(other).speed_x == Fixed::from_int(1));
}

TEST_CASE("in emulation buckets 10..34 any other entity's answer under the bounce is yes", "[responses]") {
    BounceFloor floor(2, 0);
    floor.state.settings.emulation_bucket = 20;
    floor.entity(floor.stone).bounce_y = Fixed::from_raw(0x8000);
    CHECK(floor.hit());
    CHECK(floor.entity(floor.stone).speed_y == Fixed::from_int(-1));
}

TEST_CASE("the plain wind field weighs the forces with no bounce set", "[responses]") {
    BounceFloor floor(1, 0x10000);
    floor.state.settings.bounce = 0;
    floor.state.settings.wind_delivery = WindDelivery::PLAIN;
    CHECK(floor.hit());
    CHECK(floor.entity(floor.stone).speed_y == Fixed{});
}

TEST_CASE("in emulation buckets 10..34 a worm's answer under the bounce is its bounce's low byte", "[responses]") {
    for (const auto& [bounce, answer] : {std::pair{0x8000, false}, std::pair{0x8001, true}}) {
        TestWorld world;
        world.state.settings.bounce = 3;
        world.state.settings.emulation_bucket = 20;
        const ObjectId worm = world.worm_id(1, 1);
        world.entity(worm).bounce_y = Fixed::from_raw(bounce);
        bool result = !answer;
        world.call(worm, [&](auto&, MatchDelivery& delivery) {
            EntityBase* const base = entity_of(delivery.context(), worm);
            result = base_confirm_hit(delivery, *base, world.landscape, HitSide::DOWN);
        });
        CHECK(result == answer);
    }
}

TEST_CASE("the radial wind field's pull toward the centre weighs against the bounce", "[responses]") {
    // Falling at a pixel a frame with half its bounce: above the centre the
    // field pulls a pixel down, with the fall; below it, against it.
    for (const auto& [y, speed_after] : {std::pair{20, 0}, std::pair{44, -0x8000}}) {
        BounceFloor floor(1, 0x10000);
        floor.state.settings.bounce = 0;
        floor.state.settings.wind_delivery = WindDelivery::RADIAL;
        floor.state.setup.map_width = 64;
        floor.state.setup.map_height = 64;
        floor.entity(floor.stone).x = Fixed::from_int(32);
        floor.entity(floor.stone).y = Fixed::from_int(y);
        CHECK(floor.hit());
        CHECK(floor.entity(floor.stone).speed_y == Fixed::from_raw(speed_after));
        CHECK(floor.state.unported.parts.empty());
    }
}

TEST_CASE("where the field writes no forces, a hit down weighs its direction as the force", "[responses]") {
    // At the radial field's centre: from below (3) the force of 3 outweighs
    // a fall of 4 with half its bounce; from above (1) it does not.
    for (const auto& [direction, speed_after] : {std::pair{HitSide::DOWN, 0}, std::pair{HitSide::UP, -2}}) {
        TestWorld world;
        world.state.settings.wind_delivery = WindDelivery::RADIAL;
        const ObjectId stone = world.add_stone(0, 0);
        world.entity(stone).speed_y = Fixed::from_raw(4);
        world.entity(stone).bounce_y = Fixed::from_raw(0x8000);
        CHECK(confirm(world, stone, world.landscape, direction));
        CHECK(world.entity(stone).speed_y == Fixed::from_raw(speed_after));
        CHECK(world.entity(stone).bounce_y == Fixed::from_raw(0x8000));
        CHECK(world.state.unported.parts.empty());
    }
}

TEST_CASE("where the field writes no forces, a hit across weighs the other's address, a large push forward",
          "[responses]") {
    // Moving on into the wall the push holds the bounce off; moving away it
    // has the other sign and the entity bounces.
    for (const auto& [speed, speed_after] : {std::pair{0x20000, 0}, std::pair{-0x20000, 0x10000}}) {
        TestWorld world;
        world.state.settings.wind_delivery = WindDelivery::RADIAL;
        const ObjectId stone = world.add_stone(0, 0);
        world.entity(stone).speed_x = Fixed::from_raw(speed);
        world.entity(stone).bounce_x = Fixed::from_raw(0x8000);
        CHECK(confirm(world, stone, world.landscape, HitSide::LEFT));
        CHECK(world.entity(stone).speed_x == Fixed::from_raw(speed_after));
        CHECK(world.state.unported.parts.empty());
    }
}

TEST_CASE("under the bounce in emulation bucket 9 a worm's hit weighs its own arguments", "[responses]") {
    // A worm is not caught by the rule of modes 3..9, and mode 9 asks the
    // field for nothing.
    for (const std::uint8_t bounce : std::initializer_list<std::uint8_t>{0, 3}) {
        TestWorld world;
        world.state.settings.emulation_bucket = 9;
        world.state.settings.wind_delivery = WindDelivery::RADIAL;
        world.state.settings.bounce = bounce;
        const ObjectId worm = world.worm_id(1, 1);
        world.entity(worm).speed_y = Fixed::from_raw(4);
        world.entity(worm).bounce_y = Fixed::from_raw(0x8000);
        world.call(worm, [&](auto&, MatchDelivery& delivery) {
            EntityBase* const base = entity_of(delivery.context(), worm);
            CHECK(base_confirm_hit(delivery, *base, world.landscape, HitSide::DOWN));
        });
        // With the bounce the direction's 3 holds the bounce off; without it
        // nothing is weighed.
        CHECK(world.entity(worm).speed_y == Fixed::from_raw(bounce != 0 ? 0 : -2));
        CHECK(world.state.unported.parts.empty());
    }
}

TEST_CASE("a hit from above or below reverses the vertical speed; one from no side does nothing", "[responses]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 20);
    EntityBlock& entity = world.entity(stone);
    entity.speed_x = Fixed::from_int(2);
    entity.speed_y = Fixed::from_int(3);
    entity.friction = Fixed::from_raw(0x8000);
    entity.bounce_y = Fixed::from_raw(0x8000);
    CHECK(confirm(world, stone, world.landscape, HitSide::DOWN));
    CHECK(entity.speed_x == Fixed::from_int(1));
    CHECK(entity.speed_y == Fixed::from_raw(-0x18000));
    // From above, the same.
    CHECK(confirm(world, stone, world.landscape, HitSide::UP));
    CHECK(entity.speed_x == Fixed::from_raw(0x8000));
    CHECK(entity.speed_y == Fixed::from_raw(0xC000));
    CHECK(confirm(world, stone, world.landscape, HitSide::NONE));
    CHECK(entity.speed_x == Fixed::from_raw(0x8000));
    CHECK(entity.speed_y == Fixed::from_raw(0xC000));
}

TEST_CASE("an entity that steps past walls slips a pixel up past a low wall", "[responses]") {
    Wall wall;
    wall.block().resting = 1;
    CHECK(confirm(wall, wall.mover, wall.landscape, HitSide::RIGHT));
    CHECK(wall.block().x == Fixed::from_int(11));
    CHECK(wall.block().y == Fixed::from_int(19));
    CHECK(wall.block().resting == 0);
    // It keeps 30/32 of its friction of the speed.
    CHECK(wall.block().speed_x == Fixed::from_raw(0x1E000));

    // Moving left it slips to the left.
    Wall left;
    left.solid(9, 20, 10, 21);
    left.block().speed_x = Fixed::from_int(-2);
    CHECK(confirm(left, left.mover, left.landscape, HitSide::LEFT));
    CHECK(left.block().x == Fixed::from_int(9));
    CHECK(left.block().y == Fixed::from_int(19));
    CHECK(left.block().speed_x == Fixed::from_raw(-0x1E000));
}

TEST_CASE("a wall too tall to slip past bounces the entity", "[responses]") {
    Wall wall;
    wall.solid(11, 19, 12, 22);
    CHECK(confirm(wall, wall.mover, wall.landscape, HitSide::RIGHT));
    CHECK(wall.block().x == Fixed::from_int(10));
    CHECK(wall.block().y == Fixed::from_int(20));
    CHECK(wall.block().speed_x == Fixed::from_int(-1));
}

TEST_CASE("before logic version 434 an entity in the way is stepped around without a hit", "[responses]") {
    Wall wall(layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES));
    wall.state.settings.logic_version = 433;
    const ObjectId stone = wall.add_stone(11, 19);
    CHECK(confirm(wall, wall.mover, wall.landscape, HitSide::RIGHT));
    // Not up past the stone, but down.
    CHECK(wall.block().x == Fixed::from_int(11));
    CHECK(wall.block().y == Fixed::from_int(21));
    CHECK(wall.entity(stone).speed_x == Fixed());
}

TEST_CASE("from 434 an entity in the way takes the hit, and a second hit stops the step", "[responses]") {
    Wall wall(layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES));
    const ObjectId stone = wall.add_stone(11, 19);
    CHECK(confirm(wall, wall.mover, wall.landscape, HitSide::RIGHT));
    // The stone took the hit twice, the second time with nothing to trade;
    // the mover neither moved nor bounced.
    CHECK(wall.block().x == Fixed::from_int(10));
    CHECK(wall.block().y == Fixed::from_int(20));
    CHECK(wall.block().speed_x == Fixed::from_int(1));
    CHECK(wall.entity(stone).speed_x == Fixed::from_int(1));
}

TEST_CASE("an entity in the way that does not take the hit is stepped around", "[responses]") {
    Wall wall(layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::STANDING_WORMS));
    // A standing worm takes no hit from a gravestone.
    wall.place_worm(1, 1, 11, 19);
    CHECK(confirm(wall, wall.mover, wall.landscape, HitSide::RIGHT));
    CHECK(wall.block().x == Fixed::from_int(11));
    CHECK(wall.block().y == Fixed::from_int(21));
    CHECK(state_of(wall.worm(1, 1)) == WormState::IDLE);
}

TEST_CASE("a swimming worm stepping past a wall is stopped by a second hit on an entity", "[responses]") {
    Wall wall(layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES));
    const ObjectId stone = wall.add_stone(11, 19);
    EntityBlock& worm = wall.place_worm(1, 1, 10, 20, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::GRAVESTONES));
    worm.state = std::to_underlying(WormState::SWIMMING);
    worm.steps_past_walls = 1;
    worm.speed_x = Fixed::from_int(2);
    CHECK(confirm(wall, wall.worm_id(1, 1), wall.landscape, HitSide::RIGHT));
    CHECK(worm.x == Fixed::from_int(10));
    CHECK(worm.y == Fixed::from_int(20));
    CHECK(worm.speed_x == Fixed::from_int(1));
    CHECK(wall.entity(stone).speed_x == Fixed::from_int(1));
}

TEST_CASE("a worm stepping past a wall knocks a standing worm out of its way", "[responses]") {
    TestWorld world({2});
    world.state.settings.logic_version = 500;
    world.state.data.random.match_random = 77;
    world.solid(11, 20, 12, 21);
    // A flung worm among the moving worms, and a standing one above the wall.
    EntityBlock& flung = world.place_worm(1, 1, 10, 20, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::STANDING_WORMS));
    change_layer(world.state, world.worm_id(1, 1), Layer::MOVING_WORMS);
    flung.state = std::to_underlying(WormState::FLYING);
    flung.steps_past_walls = 1;
    flung.speed_x = Fixed::from_int(2);
    EntityBlock& standing = world.place_worm(1, 2, 11, 19);
    CHECK(confirm(world, world.worm_id(1, 1), world.landscape, HitSide::RIGHT));
    // The standing worm took the push, flies, and left for the moving worms'
    // layer, which the flung worm does not collide with: its way is free.
    CHECK(worm_state_of(standing) == WormState::FLYING);
    CHECK(standing.layer == Layer::MOVING_WORMS);
    CHECK(standing.speed_x == Fixed::from_int(2));
    CHECK(flung.x == Fixed::from_int(11));
    CHECK(flung.y == Fixed::from_int(19));
    // One draw: the knocked worm's voice.
    CHECK(world.state.data.random.match_random == wh::math::MatchRandom(77).next(0));
}

TEST_CASE("an arc that runs into something reverses, unless it hands its speed to a swinging worm", "[responses]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 20);
    const ObjectId layer5 = world.add_stone(11, 20, layer_bit(Layer::LANDSCAPE), Layer::SWINGING_WORMS);
    const ObjectId other = world.add_stone(12, 20);
    EntityBlock& entity = world.entity(stone);
    entity.restitution = Fixed::from_raw(0x8000);
    const auto launch = [&] {
        entity.speed_x = Fixed::from_int(2);
        entity.speed_y = Fixed::from_int(-4);
    };
    launch();
    arc(world, stone, layer5);
    CHECK(entity.speed_x == Fixed::from_int(-1));
    CHECK(entity.speed_y == Fixed::from_int(2));
    CHECK(world.entity(layer5).speed_x == Fixed());

    // With the newer control rules a layer-5 entity takes the speed.
    world.state.setup.control_rules = 2;
    launch();
    arc(world, stone, layer5);
    CHECK(entity.speed_x == Fixed());
    CHECK(entity.speed_y == Fixed());
    CHECK(world.entity(layer5).speed_x == Fixed::from_int(1));
    CHECK(world.entity(layer5).speed_y == Fixed::from_int(-2));

    // Anything else still turns it back.
    for (const ObjectId hit : {other, world.teams[0]}) {
        launch();
        arc(world, stone, hit);
        CHECK(entity.speed_x == Fixed::from_int(-1));
        CHECK(entity.speed_y == Fixed::from_int(2));
    }
}

TEST_CASE("an impulse is divided by the mass, unless the entity holds impulses back", "[responses]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 20);
    EntityBlock& entity = world.entity(stone);
    entity.mass = Fixed::from_int(2);
    CHECK(kick(world, stone, 0x40000, -0x20000, 7));
    CHECK(entity.speed_x == Fixed::from_int(2));
    CHECK(entity.speed_y == Fixed::from_int(-1));
    CHECK(entity.spin == 7);

    for (const std::int32_t hold : {1, -1}) {
        entity.settle_hold = hold;
        CHECK_FALSE(kick(world, stone, 0x40000, -0x20000, 7));
        CHECK(entity.speed_x == Fixed::from_int(2));
        CHECK(entity.spin == 7);
    }
}
