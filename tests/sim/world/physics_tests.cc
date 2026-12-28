// SPDX-License-Identifier: GPL-3.0-or-later
// The world's physics pass: resting entities, the water, gravity and wind,
// the moves and their hits, the roll, the scheme's speed limit and the
// earthquake's shake.
#include <world/collision.hh>
#include <world/physics.hh>
#include <worms/worm.hh>

#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::px;

namespace {

constexpr std::uint32_t FLOATS = 0x400000;  // the bit an entity that floats collides with the water by

void run(TestWorld& world) {
    world.with_delivery([](MatchDelivery& delivery) { run_physics(delivery); });
}

// A world pulling down by a pixel a frame.
TestWorld heavy() {
    TestWorld world;
    world.state.world.water.gravity = 0x10000;
    return world;
}

}  // namespace

TEST_CASE("an entity is physically active while it moves, floats or was pushed", "[physics]") {
    CHECK_FALSE(physically_active(EntityBlock{}));

    for (const auto field : {&EntityBlock::active_this_tick, &EntityBlock::accelerated}) {
        EntityBlock block{};
        block.*field = 1;
        CHECK(physically_active(block));
    }

    EntityBlock drowned{};
    drowned.drowned = 1;
    CHECK(physically_active(drowned));
    EntityBlock moving{};
    moving.speed_y = Fixed::from_raw(-1);
    CHECK(physically_active(moving));
}

TEST_CASE("the scheme's air drag and wind push fill an entity's default forces", "[physics]") {
    TestWorld world;
    world.state.settings.air_drag = 0x1000;
    world.state.settings.wind_push = 0x2000;
    EntityBase& land = *entity_of(world.state, world.landscape);
    land.block.speed_scale = Fixed::from_int(1);
    fill_default_forces(world.state, land, world.landscape);
    CHECK(land.block.speed_scale == Fixed::from_raw(0xF000));
    CHECK(land.block.wind_scale == Fixed::from_raw(0x2000));
    // Forces already set are kept.
    land.block.wind_scale = Fixed::from_raw(5);
    fill_default_forces(world.state, land, world.landscape);
    CHECK(land.block.speed_scale == Fixed::from_raw(0xF000));
    CHECK(land.block.wind_scale == Fixed::from_raw(5));
    // An entity the tree does not know is not a worm.
    EntityBase loose{};
    loose.block.speed_scale = Fixed::from_int(1);
    fill_default_forces(world.state, loose, ObjectId{999});
    CHECK(loose.block.speed_scale == Fixed::from_raw(0xF000));
}

TEST_CASE("worms take the default forces only by the scheme's flags, gravestones never", "[physics]") {
    TestWorld world;
    world.state.settings.air_drag = 0x1000;
    world.state.settings.wind_push = 0x2000;
    EntityBase& worm = world.worm(1, 1).entity;
    worm.block.speed_scale = Fixed::from_int(1);
    fill_default_forces(world.state, worm, world.worm_id(1, 1));
    CHECK(worm.block.speed_scale == Fixed::from_int(1));
    CHECK(worm.block.wind_scale == Fixed());
    world.state.settings.air_drag_on_worms = true;
    world.state.settings.wind_push_on_worms = true;
    fill_default_forces(world.state, worm, world.worm_id(1, 1));
    CHECK(worm.block.speed_scale == Fixed::from_raw(0xF000));
    CHECK(worm.block.wind_scale == Fixed::from_raw(0x2000));

    const ObjectId stone = world.add_stone(5, 5);
    EntityBase& entity = *entity_of(world.state, stone);
    fill_default_forces(world.state, entity, stone);
    CHECK(entity.block.speed_scale == Fixed::from_int(1));
    CHECK(entity.block.wind_scale == Fixed());
    // Without drag or push there is nothing to fill.
    world.state.settings.air_drag = 0;
    world.state.settings.wind_push = 0;
    EntityBase& land = *entity_of(world.state, world.landscape);
    land.block.speed_scale = Fixed::from_int(1);
    fill_default_forces(world.state, land, world.landscape);
    CHECK(land.block.speed_scale == Fixed::from_int(1));
    CHECK(land.block.wind_scale == Fixed());
}

TEST_CASE("a resting entity is looked at only every thirteenth frame", "[physics]") {
    TestWorld world = heavy();
    // Third in the world's list, after the landscape and the worm: it is
    // looked at when the frame plus 3 is a multiple of 13.
    const ObjectId stone = world.add_stone(10, 10);
    world.entity(stone).resting = 1;
    run(world);
    CHECK(world.entity(stone).resting == 1);
    CHECK(world.entity(stone).y == px(10));
    world.state.data.frame.frame = 10;
    run(world);
    CHECK(world.entity(stone).resting == 0);
    CHECK(world.entity(stone).speed_y == px(1));
    CHECK(world.entity(stone).y == px(11));
}

TEST_CASE("in a match that waits between its rounds a resting entity is looked at every frame", "[physics]") {
    TestWorld world = heavy();
    world.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    world.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    world.state.setup.network = true;
    REQUIRE(rounds_gated(world.state));
    const ObjectId standing = world.add_stone(10, 10);
    const ObjectId falling = world.add_stone(20, 10);
    world.solid(10, 11, 11, 12);
    // What it stands on goes: it falls at once, whatever came before it into
    // the world.
    for (const ObjectId stone : {standing, falling}) {
        world.entity(stone).resting = 1;
    }
    run(world);
    CHECK(world.entity(standing).resting == 1);
    CHECK(world.entity(standing).y == px(10));
    CHECK(world.entity(falling).resting == 0);
    CHECK(world.entity(falling).y == px(11));
}

TEST_CASE("gravity pulls an entity unless it rests on something", "[physics]") {
    TestWorld world = heavy();
    world.solid(10, 11, 11, 12);
    const ObjectId resting = world.add_stone(10, 10);
    const ObjectId falling = world.add_stone(20, 10);
    run(world);
    CHECK(world.entity(resting).speed_y == Fixed());
    CHECK(world.entity(resting).resting == 1);
    CHECK(world.entity(falling).speed_y == px(1));
    CHECK(world.entity(falling).y == px(11));
    CHECK(world.entity(falling).resting == 0);
}

TEST_CASE("a moving entity feels gravity even with something right below it", "[physics]") {
    for (const auto& [speed_x, speed_y] : {std::pair{1, 0}, std::pair{0, -2}}) {
        INFO("speed " << speed_x << ", " << speed_y);
        TestWorld world = heavy();
        world.solid(10, 11, 11, 12);
        const ObjectId stone = world.add_stone(10, 10);
        world.entity(stone).speed_x = px(speed_x);
        world.entity(stone).speed_y = px(speed_y);
        run(world);
        CHECK(world.entity(stone).speed_y == px(speed_y + 1));
        CHECK(world.entity(stone).x == px(10 + speed_x));
        CHECK(world.entity(stone).y == px(10 + speed_y + 1));
    }
}

TEST_CASE("an entity that holds its settle is left out of the physics", "[physics]") {
    for (const std::int32_t hold : {1, -1}) {
        INFO("hold " << hold);
        TestWorld world = heavy();
        const ObjectId stone = world.add_stone(10, 10);
        world.entity(stone).settle_hold = hold;
        world.entity(stone).speed_x = px(1);
        run(world);
        CHECK(world.entity(stone).x == px(10));
        CHECK(world.entity(stone).speed_y == Fixed());
        CHECK(world.entity(stone).resting == 0);
    }
}

TEST_CASE("the wind pushes an entity unless something is beside it", "[physics]") {
    TestWorld world = heavy();
    world.state.world.water.wind = 0x8000;
    world.solid(31, 10, 32, 11);
    const ObjectId free = world.add_stone(20, 10);
    const ObjectId walled = world.add_stone(30, 10);
    for (const ObjectId stone : {free, walled}) {
        world.entity(stone).wind_scale = Fixed::from_int(1);
    }

    run(world);
    CHECK(world.entity(free).speed_x == Fixed::from_raw(0x8000));
    CHECK(world.entity(walled).speed_x == Fixed());
    CHECK(world.entity(walled).speed_y == px(1));
}

TEST_CASE("negative gravity pulls up unless something is above", "[physics]") {
    TestWorld world;
    world.state.world.water.gravity = -0x10000;
    world.solid(10, 9, 11, 10);
    const ObjectId held = world.add_stone(10, 10);
    const ObjectId rising = world.add_stone(20, 10);
    run(world);
    CHECK(world.entity(held).speed_y == Fixed());
    CHECK(world.entity(rising).speed_y == px(-1));
    CHECK(world.entity(rising).y == px(9));
}

TEST_CASE("without gravity an entity feels no force, not even the wind", "[physics]") {
    TestWorld world;
    world.state.world.water.wind = 0x10000;
    const ObjectId stone = world.add_stone(10, 10);
    world.entity(stone).wind_scale = Fixed::from_int(1);
    run(world);
    CHECK(world.entity(stone).speed_x == Fixed());
    // Still, with nothing below: it rests.
    CHECK(world.entity(stone).resting == 1);
}

TEST_CASE("a still entity held by a zero speed scale stays awake unless it rests on something", "[physics]") {
    TestWorld world = heavy();
    world.solid(20, 11, 21, 12);
    const ObjectId hanging = world.add_stone(10, 10);
    const ObjectId standing = world.add_stone(20, 10);
    for (const ObjectId stone : {hanging, standing}) {
        // A negative resting counts as moving: gravity pulls, then the
        // scale takes the speed away.
        world.entity(stone).resting = -1;
        world.entity(stone).speed_scale = Fixed();
    }

    run(world);
    CHECK(world.entity(hanging).speed_y == Fixed());
    CHECK(world.entity(hanging).accelerated == 1);
    CHECK(world.entity(hanging).resting == -1);
    CHECK(world.entity(standing).accelerated == 0);
    CHECK(world.entity(standing).resting == 1);
}

TEST_CASE("under the water a floating entity is slowed by its buoyancy and lifted", "[physics]") {
    TestWorld world = heavy();
    world.state.world.water.water_level = 40;
    const ObjectId stone = world.add_stone(10, 45, FLOATS | layer_bit(Layer::LANDSCAPE));
    world.entity(stone).speed_x = px(1);
    world.entity(stone).speed_y = px(2);
    run(world);
    // 0.8 of each speed, 0.3 of a pixel up, and no gravity.
    CHECK(world.entity(stone).speed_x == Fixed::from_raw(0xCCCC));
    CHECK(world.entity(stone).speed_y == Fixed::from_raw(0x1E664));
    CHECK(world.entity(stone).drowned == 1u);
}

TEST_CASE("under the water an entity that does not float falls", "[physics]") {
    TestWorld world = heavy();
    world.state.world.water.water_level = 40;
    const ObjectId stone = world.add_stone(10, 45);
    run(world);
    CHECK(world.entity(stone).speed_y == px(1));
    CHECK(world.entity(stone).drowned == 0u);
}

TEST_CASE("an entity already afloat does not skim, however fast and flat", "[physics]") {
    TestWorld world;
    world.state.world.water.water_level = 40;
    const ObjectId stone = world.add_stone(10, 45, FLOATS | layer_bit(Layer::LANDSCAPE));
    EntityBlock& block = world.entity(stone);
    block.drowned = 1;
    block.speed_x = px(7);
    block.speed_y = px(1);
    run(world);
    // 0.8 of each speed and 0.3 of a pixel up, as for any entity under the
    // water; one that skims has its fall turned back instead.
    CHECK(block.speed_x == Fixed::from_raw(0x59994));
    CHECK(block.speed_y == Fixed::from_raw(0x11998));
    CHECK(block.y == Fixed::from_raw(0x2E1998));
    CHECK(block.drowned == 1u);
}

TEST_CASE("a fast, flat entity skims off the water's surface", "[physics]") {
    TestWorld world;
    world.state.world.water.water_level = 40;
    const ObjectId stone = world.add_stone(10, 45, FLOATS | layer_bit(Layer::LANDSCAPE));
    world.entity(stone).speed_x = px(7);
    world.entity(stone).speed_y = px(1);
    run(world);
    // Up to the surface, 0.8 of its speed across and its fall turned back.
    CHECK(world.entity(stone).speed_x == Fixed::from_raw(0x59994));
    CHECK(world.entity(stone).speed_y == px(-1));
    CHECK(world.entity(stone).y == px(39));
    CHECK(world.entity(stone).x == Fixed::from_raw(0xF9994));
    CHECK(world.entity(stone).drowned == 0u);
}

TEST_CASE("a skim needs speed, a flat path and a free surface", "[physics]") {
    struct Case {
        std::int32_t speed_x;
        std::int32_t speed_y;
        std::int32_t splash;
        bool surface_blocked;
        std::int32_t floated_speed_y;  // 0.8 of the speed, plus 19660
    };

    for (const Case& test : {Case{7, 1, 1, true, 72088}, Case{30, 8, 1, false, 439084}, Case{5, 1, 2, false, 72088},
                             Case{7, 3, 1, false, 176944}}) {
        INFO("speed " << test.speed_x << ", " << test.speed_y << " splash " << test.splash);
        TestWorld world;
        world.state.world.water.water_level = 40;

        if (test.surface_blocked) {
            world.solid(10, 40, 11, 41);
        }

        const ObjectId stone = world.add_stone(10, 45, FLOATS | layer_bit(Layer::LANDSCAPE));
        EntityBlock& block = world.entity(stone);
        block.speed_x = px(test.speed_x);
        block.speed_y = px(test.speed_y);
        block.splash_factor = px(test.splash);
        run(world);
        CHECK(block.drowned == 1u);
        CHECK(block.speed_y == Fixed::from_raw(test.floated_speed_y));
    }
}

namespace {

// The forces on the stone `id` alone.
void forces(TestWorld& world, ObjectId id) { apply_forces(world.state, id, *entity_of(world.state, id)); }

}  // namespace

TEST_CASE("in emulation bucket 10 without a field an entity feels the plain forces, and one on a line its gravity",
          "[physics]") {
    TestWorld world = heavy();
    world.state.settings.emulation_bucket = 10;
    const ObjectId falling = world.add_stone(10, 10);
    forces(world, falling);
    CHECK(world.entity(falling).speed_y == px(1));
    const ObjectId hanging = world.add_stone(30, 10);
    world.entity(hanging).projectile_physics = 1;
    world.entity(hanging).gravity_scale = Fixed::from_raw(0x8000);
    forces(world, hanging);
    CHECK(world.entity(hanging).speed_y == Fixed::from_raw(0x8000));
    CHECK(world.entity(hanging).accelerated == 1);
    CHECK(world.state.unported.parts.empty());
}

TEST_CASE("in emulation bucket 10 a plain field pulls an entity on a line by its pull, not the world's gravity",
          "[physics]") {
    for (const std::int8_t mode : {std::int8_t{10}, std::int8_t{0}}) {
        CAPTURE(mode);
        TestWorld world = heavy();
        world.state.settings.emulation_bucket = mode;
        world.state.settings.wind_delivery = WindDelivery::PLAIN;
        world.state.settings.field_gravity = 0x8000;
        const ObjectId hanging = world.add_stone(10, 10);
        world.entity(hanging).projectile_physics = 1;
        forces(world, hanging);
        CHECK(world.entity(hanging).speed_y == (mode == 10 ? Fixed::from_raw(0x8000) : px(1)));
    }
}

TEST_CASE("in emulation bucket 10 an entity a plain field does not pull slows by the products' unsigned high halves",
          "[physics]") {
    struct Case {
        std::int8_t mode;
        std::int32_t settle_below;
        std::int32_t speed_x;
        std::int32_t speed_y;
        std::int32_t accelerated;
    };

    // A scale of a half: 3 px across is 0x30000 * 0x8000, 0x80000000 on 32
    // bits; -2 px down wraps to 0. Divided, they are 1.5 and -1.
    for (const Case test :
         {Case{10, 0x100, 0x8000, 0, 1}, Case{10, 0x10000, 0, 0, 0}, Case{0, 0x100, 0x18000, -0x10000, 1}}) {
        CAPTURE(test.mode, test.settle_below);
        TestWorld world = heavy();
        world.state.settings.emulation_bucket = test.mode;
        world.state.settings.wind_delivery = WindDelivery::PLAIN;
        world.state.settings.field_gravity = 0;
        world.state.world.settling.settle_below = Fixed::from_raw(test.settle_below);
        const ObjectId still = world.add_stone(10, 10);
        EntityBlock& block = world.entity(still);
        block.speed_scale = Fixed::from_raw(0x8000);
        block.speed_x = px(3);
        block.speed_y = px(-2);
        forces(world, still);
        CHECK(block.speed_x == Fixed::from_raw(test.speed_x));
        CHECK(block.speed_y == Fixed::from_raw(test.speed_y));
        CHECK(block.accelerated == test.accelerated);
    }
}

TEST_CASE("the scheme's wind field takes the forces, or gives the plain ones its pull", "[physics]") {
    // A plain field of 0.5 pulls by 0.5: three quarters of it, over WA.exe's
    // divisor of 0.75.
    TestWorld field = heavy();
    field.state.settings.wind_delivery = WindDelivery::PLAIN;
    field.state.settings.field_gravity = 0x8000;
    const ObjectId pulled = field.add_stone(10, 10);
    run(field);
    CHECK(field.state.unported.parts.empty());
    CHECK(field.entity(pulled).speed_y == Fixed::from_raw(0x8000));

    // A radial field pulls toward the map's centre, (32, 32).
    TestWorld radial = heavy();
    radial.state.setup.map_width = 64;
    radial.state.setup.map_height = 64;
    radial.state.settings.wind_delivery = WindDelivery::RADIAL;
    radial.state.settings.field_gravity = -0x10000;
    const ObjectId pushed = radial.add_stone(32, 10);
    run(radial);
    CHECK(radial.entity(pushed).speed_y == px(-1));

    // In emulation bucket 9 the field leaves the plain forces.
    TestWorld mode9 = heavy();
    mode9.state.settings.wind_delivery = WindDelivery::PLAIN;
    mode9.state.settings.emulation_bucket = 9;
    const ObjectId falling = mode9.add_stone(10, 10);
    run(mode9);
    CHECK(mode9.state.unported.parts.empty());
    CHECK(mode9.entity(falling).speed_y == px(1));
}

TEST_CASE("an entity whose line lost its hold falls off it, not moving that frame", "[physics]") {
    TestWorld world = heavy();
    const ObjectId stone = world.add_stone(10, 10);
    world.entity(stone).projectile_physics = 1;
    world.entity(stone).wind_scale = Fixed::from_int(1);
    world.state.world.water.wind = 0x10000;
    run(world);
    CHECK(world.entity(stone).projectile_physics == 0);
    CHECK(world.entity(stone).speed_y == px(1));
    CHECK(world.entity(stone).speed_x == Fixed());
    CHECK(world.entity(stone).accelerated == 1);
    CHECK(world.entity(stone).y == px(10));
    // Without gravity nothing changes.
    world.state.world.water.gravity = 0;
    world.entity(stone).speed_y = Fixed();
    run(world);
    CHECK(world.entity(stone).speed_y == Fixed());
    CHECK(world.entity(stone).accelerated == 0);
}

TEST_CASE("a rolling entity's spin follows its speed", "[physics]") {
    TestWorld world;
    const ObjectId rolling = world.add_stone(10, 10);
    world.entity(rolling).speed_x = px(1);
    const ObjectId sliding = world.add_stone(10, 20);
    world.entity(sliding).speed_x = px(1);
    world.entity(sliding).roll_factor = 0;
    world.entity(sliding).spin = 5;
    run(world);
    // 1.0 / (411774 * 16 / 65536).
    CHECK(world.entity(rolling).spin == 651);
    CHECK(world.entity(rolling).angle == 651u);
    CHECK(world.entity(sliding).spin == 5);
    CHECK(world.entity(sliding).angle == 0u);
}

TEST_CASE("a falling entity's spin follows its fall, turned by its run", "[physics]") {
    for (const auto& [speed_x, spin] : {std::pair{-1, -1303}, std::pair{1, 1303}}) {
        INFO("speed " << speed_x);
        TestWorld world;
        const ObjectId stone = world.add_stone(10, 10);
        world.entity(stone).speed_x = px(speed_x);
        world.entity(stone).speed_y = px(6);
        run(world);
        // A third of the fall, 2.0, over 411774 * 16 / 65536.
        CHECK(world.entity(stone).spin == spin);
        CHECK(world.entity(stone).angle == static_cast<std::uint32_t>(spin));
    }
}

TEST_CASE("a roll WA.exe divides out of range is the fault it would stop on", "[physics]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(10, 10);
    // A factor of 1: the divisor is 6, and a third of 10 pixels over it does
    // not fit.
    world.entity(stone).roll_factor = 1;
    world.entity(stone).speed_y = px(10);
    world.entity(stone).spin = 3;
    run(world);
    CHECK(noted(world.state, "a division WA.exe faults on (an entity's roll)"));
    CHECK(world.entity(stone).spin == 3);
    CHECK(world.entity(stone).y == px(20));
}

TEST_CASE("a floating entity stops at the bottom of the map from logic version 224", "[physics]") {
    for (const std::int32_t version : {224, 223}) {
        INFO("logic version " << version);
        TestWorld world;
        world.state.settings.logic_version = version;
        world.state.world.water.water_level = 2000;
        const ObjectId floating = world.add_stone(10, 1005, FLOATS | layer_bit(Layer::LANDSCAPE));
        const ObjectId sinking = world.add_stone(20, 1005);
        run(world);
        CHECK(world.entity(floating).drowned == (version >= 224 ? 1u : 0u));
        CHECK(world.entity(floating).y == px(version >= 224 ? 1000 : 1005));
        CHECK(world.entity(sinking).drowned == 0u);
        CHECK(world.entity(sinking).y == px(1005));
    }
}

TEST_CASE("an entity's step ends at its second hit, even with time left", "[physics]") {
    TestWorld world;
    world.solid(12, 10, 13, 11);
    world.solid(8, 10, 9, 11);
    const ObjectId stone = world.add_stone(10, 10);
    world.entity(stone).bounce_x = Fixed::from_int(1);
    world.entity(stone).speed_x = px(8);
    run(world);
    // Off the wall at 12 and back off the wall at 8 with half the step to
    // go, which it does not take.
    CHECK(world.entity(stone).x == px(9));
    CHECK(world.entity(stone).speed_x == px(8));
}

TEST_CASE("speeds are held to the scheme's limit after the move", "[physics]") {
    TestWorld world;
    world.state.settings.max_speed = 0x20000;
    const ObjectId stone = world.add_stone(10, 20);
    world.entity(stone).speed_x = px(5);
    world.entity(stone).speed_y = px(-5);
    run(world);
    CHECK(world.entity(stone).x == px(15));
    CHECK(world.entity(stone).y == px(15));
    CHECK(world.entity(stone).speed_x == px(2));
    CHECK(world.entity(stone).speed_y == px(-2));
}

TEST_CASE("a worm's hit on a moving worm does not count against the two hits of a step", "[physics]") {
    TestWorld world({2});
    // Worm 1 between the landscape at 20 and worm 2, charging a weapon among
    // the moving worms, at 22; it bounces off both at half its speed.
    world.solid(20, 20, 21, 21);
    EntityBlock& mover = world.place_worm(1, 1, 21, 20, layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::MOVING_WORMS));
    mover.speed_x = px(2);
    mover.bounce_x = Fixed::from_raw(0x8000);
    world.place_worm(1, 2, 22, 20).state = std::to_underlying(WormState::CHARGING);
    change_layer(world.state, world.worm_id(1, 2), Layer::MOVING_WORMS);
    run(world);
    // Off worm 2 (not counted) at -1, off the landscape at 0.5, and on to
    // 21.5 with the time left; had the first hit counted, the step would
    // have ended at 21.
    CHECK(mover.speed_x == Fixed::from_raw(0x8000));
    CHECK(mover.x == Fixed::from_raw(0x158000));
}

TEST_CASE("the earthquake shakes a resting worm of a side that does not phase through the turn's team", "[physics]") {
    struct Case {
        std::uint32_t seed;
        std::int32_t shake;
        std::int32_t speed_x;  // the two draws' pushes, (shake * (bits 8..23 - 0x8000)) >> 16
        std::int32_t speed_y;
        std::uint32_t random_after;
    };

    for (const Case& test :
         {Case{0, 0x10000, -4365, -12247, 0x47502932}, Case{1, 1, 0, 0, 0x5E8885DB}, Case{4, 1, 0, -1, 0xA4319BD6}}) {
        INFO("seed " << test.seed << " shake " << test.shake);
        TestWorld world({1, 1});
        world.state.data.random.quake_shake = test.shake;
        world.state.data.random.active_team = 1;
        world.state.data.random.match_random = test.seed;
        EntityBlock& worm = world.place_worm(1, 1, 10, 10);
        worm.state = std::to_underlying(WormState::SLIDING);
        worm.resting = 1;
        run(world);
        CHECK(worm.speed_x == Fixed::from_raw(test.speed_x));
        CHECK(worm.speed_y == Fixed::from_raw(test.speed_y));
        CHECK(world.state.data.random.match_random == test.random_after);
        // A nudge does not wake the worm.
        CHECK(worm.resting == 1);
    }
}

TEST_CASE("no nudge through phasing from level 3", "[physics]") {
    const auto nudged = [](std::int32_t active_team, std::uint8_t friendly, std::uint8_t enemy) {
        TestWorld world({1, 1});
        world.state.data.random.quake_shake = 0x10000;
        world.state.data.random.active_team = active_team;
        world.state.settings.friendly_phasing = static_cast<Phasing>(friendly);
        world.state.settings.enemy_phasing = static_cast<Phasing>(enemy);
        EntityBlock& worm = world.place_worm(1, 1, 10, 10);
        worm.state = std::to_underlying(WormState::SLIDING);
        worm.resting = 1;
        run(world);
        return world.state.data.random.match_random != 0;
    };
    CHECK(nudged(1, 2, 0));
    // Without a turn's team the phasing is not asked.
    CHECK(nudged(0, 3, 3));
    CHECK_FALSE(nudged(1, 3, 0));
    // Team 2's turn: worm 1 is the enemy's.
    CHECK(nudged(2, 3, 2));
    CHECK_FALSE(nudged(2, 0, 3));
}

TEST_CASE("the earthquake does not shake a worm a force moved this frame", "[physics]") {
    TestWorld world = heavy();
    world.state.data.random.quake_shake = 0x10000;
    world.state.data.random.active_team = 1;
    EntityBlock& worm = world.place_worm(1, 1, 10, 10);
    worm.state = std::to_underlying(WormState::SLIDING);
    worm.gravity_scale = Fixed::from_int(1);
    worm.speed_scale = Fixed::from_int(1);
    run(world);
    CHECK(worm.speed_y == px(1));
    CHECK(worm.accelerated == 1);
    CHECK(world.state.data.random.match_random == 0u);
}

TEST_CASE("the earthquake shakes an entity of no team whatever the phasing", "[physics]") {
    TestWorld world;
    world.state.data.random.quake_shake = 0x10000;
    world.state.data.random.active_team = 1;
    world.state.settings.friendly_phasing = Phasing::DAMAGE;
    world.state.settings.enemy_phasing = Phasing::DAMAGE;
    const ObjectId stone = world.add_stone(20, 10);
    world.entity(stone).resting = 1;
    run(world);
    CHECK(world.state.data.random.match_random == 0x47502932u);
    CHECK(world.entity(stone).speed_x == Fixed::from_raw(-4365));
    CHECK(world.entity(stone).speed_y == Fixed::from_raw(-12247));
}

TEST_CASE("the earthquake does not shake a worm afloat", "[physics]") {
    TestWorld world;
    world.state.data.random.quake_shake = 0x10000;
    world.state.data.random.active_team = 1;
    world.state.world.water.water_level = 5;
    EntityBlock& worm = world.place_worm(1, 1, 10, 10, FLOATS | layer_bit(Layer::LANDSCAPE));
    worm.state = std::to_underlying(WormState::SLIDING);
    run(world);
    CHECK(worm.drowned == 1u);
    CHECK(world.state.data.random.match_random == 0u);
    // Out of the water, the same worm is nudged.
    worm.y = px(1);
    run(world);
    CHECK(world.state.data.random.match_random != 0u);
}

TEST_CASE("a worm the earthquake sets sliding moves to the end of the list, and from 441 is not moved twice",
          "[physics]") {
    for (const std::int32_t version : {441, 440}) {
        INFO("logic version " << version);
        TestWorld world;
        world.state.settings.logic_version = version;
        world.state.data.random.quake_shake = 0x10000;
        world.state.data.random.active_team = 1;
        EntityBlock& entity = world.worm(1, 1).entity.block;
        entity.targetable = 1;
        entity.resting = 1;
        run(world);
        CHECK(worm_state_of(entity) == WormState::SLIDING);
        CHECK(entity.layer == Layer::MOVING_WORMS);
        CHECK(world.state.world.entities.slots().back() == world.worm_id(1, 1));

        if (version >= 441) {
            CHECK(entity.x == px(130));
            CHECK(entity.y == px(500));
            CHECK(entity.speed_x == Fixed::from_raw(-4365));
            CHECK(entity.speed_y == Fixed::from_raw(-12247));
            CHECK(world.state.data.random.match_random == 0x47502932u);
        } else {
            // Settled again from its new place: it moved by the nudge, and
            // the earthquake shook it again.
            CHECK(entity.x == Fixed::from_raw(0x81EEF3));
            CHECK(entity.y == Fixed::from_raw(0x1F3D029));
            CHECK(entity.speed_x == Fixed::from_raw(15337));
            CHECK(entity.speed_y == Fixed::from_raw(18812));
            CHECK(world.state.data.random.match_random == 0xAAF95334u);
        }
    }
}
