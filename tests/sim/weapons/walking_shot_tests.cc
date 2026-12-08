// SPDX-License-Identifier: GPL-3.0-or-later
// A walking shot: its steps, jumps and drops, its crates, its gas's delay,
// its flight, take-off and landing.
#include <objects/crate.hh>
#include <weapons/projectile.hh>
#include <weapons/walking_shot.hh>
#include <weapons/weapon_settings.hh>

#include <wh/math/angle.hh>
#include <wh/math/random.hh>
#include <wh/sim/events/camera.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/shown_only.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

constexpr std::uint32_t WATER_LAYER = 0x400000;

// A shot that walks two pixels a frame and climbs or drops up to five, and
// neither jumps nor explodes where it is stuck or the ground ends.
ShotConfig walker() {
    ShotConfig shot{};
    shot.flight = Flight::WALKING;
    shot.extra_layers = layer_bit(Layer::LANDSCAPE);
    shot.friction_percent = 100;  // its walking speed
    shot.unknown_1 = 5;        // its climb
    shot.fuse_ms = 3000;
    return shot;
}

WeaponDef weapon_of(const ShotConfig& shot) {
    WeaponDef weapon{};
    weapon.parameter = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) { launch.shots.first_shot = shot; });
    return weapon;
}

// A landscape 256 pixels wide and 128 high, solid from row 101 down, with
// the listener the projectiles and crates go under, handles to give, and
// teams 1 and 2 with a worm each.
class Field : public TestWorld {
public:
    Field() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = 25};
        state.objects.add(root, listener);
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slots[1] = 10;
        state.data.handles.free_slots[2] = 11;
        state.data.handles.free_slot_count = 3;
        state.setup.shapes[5] = testing::solid_shape(1, 1);
        state.setup.map_width = 256;
        state.setup.side_limit = 2000;
        state.landscape.mask = testing::empty_mask(256, 128);
        solid(0, 101, 256, 128);
        set_alliance(2, 1);
    }

    // Team 1's worm 1 fires `shot` from pixel (x, y), at rest; its first
    // frame is over unless `fresh`.
    ObjectId fire(const ShotConfig& shot, std::int32_t x = 100, std::int32_t y = 100, bool fresh = false) {
        LaunchParams launch{};
        launch.team = 1;
        launch.worm = 1;
        launch.x = px(x);
        launch.y = px(y);
        return fire(shot, launch, fresh);
    }

    ObjectId fire(const ShotConfig& shot, const LaunchParams& launch, bool fresh = false) {
        const std::size_t before = state.objects.size();
        call(worm_id(1, 1),
             [&](auto&, MatchDelivery& delivery) { launch_projectile(delivery, weapon_of(shot), launch); });
        REQUIRE(state.objects.size() > before);
        const ObjectId id = std::prev(state.objects.end())->id;
        body(id).resting = 0;

        if (!fresh) {
            block(id).just_launched = 0;
        }

        return id;
    }

    ObjectId launcher() const { return find_registered(state.objects, 0, RegistryKind::LAUNCHER); }

    Projectile& projectile(ObjectId id) { return state.objects.get<Projectile>(id); }

    ProjectileBlock& block(ObjectId id) { return projectile(id).block; }

    EntityBlock& body(ObjectId id) { return projectile(id).entity.block; }

    template <auto Step>
    void run(ObjectId id) {
        call(id, [&](auto&, MatchDelivery& delivery) { Step(projectile(id), delivery); });
    }

    void walk(ObjectId id) { run<walk_frame>(id); }

    ObjectId drop(Weapon weapon, std::int32_t x, std::int32_t y) {
        CrateContents contents{};
        contents.kind = CrateKind::WEAPON;
        contents.weapon = weapon;
        contents.amount = 1;
        contents.drop_x = px(x);
        contents.drop_y = px(y);
        ObjectId id = NO_OBJECT;
        with_delivery([&](MatchDelivery& delivery) { id = spawn_crate(delivery, contents, CrateEntry::PARACHUTE); });
        return id;
    }

    std::int32_t& count(std::uint32_t alliance, Weapon weapon) {
        return state.data.teams.inventories.at(alliance).counts.at(weapon_index(weapon));
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

// The impulse of a jump at `degrees` with `power` from the match generator's
// next draw, toward `direction`.
std::pair<std::int32_t, std::int32_t> jump_of(std::uint32_t seed, std::int32_t degrees, std::int32_t power,
                                              std::int32_t direction) {
    wh::math::MatchRandom random(seed);
    const auto roll = static_cast<std::int32_t>(random.next(0) & 0xFFFF);
    const std::int32_t strength = (roll + 0x28000) * power * 2 / 100;
    const wh::math::Angle angle{static_cast<std::uint16_t>((degrees << 16) / 360)};
    const auto along = [strength](Fixed part) {
        return static_cast<std::int32_t>((std::int64_t{strength} * part.raw()) >> 16);
    };
    return {along(wh::math::sine(angle)) * direction, -along(wh::math::cosine(angle))};
}

std::uint32_t after_secondary_draws(int count) {
    wh::math::Lcg random;

    for (int draw = 0; draw < count; ++draw) {
        random.next();
    }

    return random.state();
}

}  // namespace

TEST_CASE("a walking shot steps along the ground at its speed, climbing and dropping", "[walking shot]") {
    struct Case {
        std::int32_t direction;
        std::array<std::int32_t, 4> step;  // solid from (left, top) to (right, 101)
        std::int32_t x;
        std::int32_t y;
    };

    for (const Case& test : {Case{1, {}, 102, 100}, Case{-1, {}, 98, 100}, Case{1, {101, 97, 256}, 102, 96},
                             Case{1, {101, 101, 256}, 102, 100}}) {
        INFO("direction " << test.direction << " step at " << test.step[1]);
        Field field;

        if (test.step[2] != 0) {
            field.solid(test.step[0], test.step[1], test.step[2], 101);
        }

        const ObjectId id = field.fire(walker());
        field.block(id).direction = test.direction;
        field.walk(id);
        CHECK(field.body(id).x == px(test.x));
        CHECK(field.body(id).y == px(test.y));
        CHECK(field.body(id).state == 0);
        CHECK(field.block(id).direction == test.direction);
        CHECK(field.state.data.random.match_random == 0u);
        CHECK(field.state.unported.parts.empty());
    }

    // Down a step of two pixels.
    Field field;
    field.solid(0, 99, 101, 101);
    const ObjectId id = field.fire(walker(), 100, 98);
    field.walk(id);
    CHECK(field.body(id).x == px(102));
    CHECK(field.body(id).y == px(100));
}

TEST_CASE("a walking shot that moves, floats or holds its impulses back does not walk", "[walking shot]") {
    for (int test = 0; test < 3; ++test) {
        INFO("case " << test);
        Field field;
        const ObjectId id = field.fire(walker());
        EntityBlock& body = field.body(id);

        if (test == 0) {
            body.speed_y = Fixed::from_raw(1);
        } else if (test == 1) {
            body.halve_impulse = 1;
        } else {
            body.drowned = 1;
        }

        field.walk(id);
        CHECK(body.x == px(100));
    }
}

TEST_CASE("a walking shot fired by a jumping worm hops at its first frame", "[walking shot]") {
    for (const WormState state : {WormState::JUMPING, WormState::IDLE}) {
        INFO("state " << std::to_underlying(state));
        Field field;
        field.record(1, 1).control_state = state;
        const ObjectId id = field.fire(walker(), 100, 100, true);
        field.walk(id);
        const bool hops = state == WormState::JUMPING;
        const auto [dx, dy] = jump_of(0, 40, 25, 1);
        CHECK(field.body(id).speed_x == Fixed::from_raw(hops ? dx : 0));
        CHECK(field.body(id).speed_y == Fixed::from_raw(hops ? dy : 0));
        CHECK(field.body(id).x == px(hops ? 100 : 102));
    }

    // A shot of no team, or one past its first frame, walks.
    Field field;
    field.record(1, 1).control_state = WormState::JUMPING;
    LaunchParams launch{};
    launch.x = px(100);
    launch.y = px(100);
    const ObjectId id = field.fire(walker(), launch, true);
    field.walk(id);
    CHECK(field.body(id).x == px(102));
}

TEST_CASE("a walking shot's first frame asks no worm of its team that is not one", "[walking shot]") {
    for (const std::int32_t worm : {0, 9}) {
        INFO("worm " << worm);
        Field field;
        LaunchParams launch{};
        launch.team = 1;
        launch.worm = worm;
        launch.x = px(100);
        launch.y = px(100);
        const ObjectId id = field.fire(walker(), launch, true);
        field.walk(id);
        CHECK(field.noted("a walking shot of no worm of its team, asked whether it was fired in a jump"));
        CHECK(field.body(id).x == px(102));
    }
}

TEST_CASE("a walking shot stuck at a wall turns round, explodes or jumps as its shot says", "[walking shot]") {
    struct Case {
        std::int32_t degrees;
        std::int32_t direction_after;
        std::int32_t state;
        bool jumps;
    };

    for (const Case& test : {Case{0, -1, 0, false}, Case{-1, 1, 1, false}, Case{90, -1, 0, true}}) {
        INFO("stuck degrees " << test.degrees);
        Field field;
        field.solid(101, 0, 256, 101);
        ShotConfig shot = walker();
        shot.bounce_explosion_push = test.degrees;
        shot.bounce_explosion_size = 50;  // the jump's power
        const ObjectId id = field.fire(shot);
        field.walk(id);
        CHECK(field.block(id).direction == test.direction_after);
        CHECK(field.body(id).state == test.state);
        CHECK(field.body(id).x == px(100));
        CHECK(field.body(id).y == px(100));
        const auto [dx, dy] = jump_of(0, test.degrees, 50, -1);
        CHECK(field.body(id).speed_x == Fixed::from_raw(test.jumps ? dx : 0));
        CHECK(field.body(id).speed_y == Fixed::from_raw(test.jumps ? dy : 0));
    }
}

TEST_CASE("a stuck walking shot that cannot rise 48 pixels does not jump", "[walking shot]") {
    Field field;
    field.solid(101, 0, 256, 101);
    field.solid(100, 52, 101, 53);
    ShotConfig shot = walker();
    shot.bounce_explosion_push = 30;
    shot.bounce_explosion_size = 50;
    const ObjectId id = field.fire(shot);
    field.walk(id);
    CHECK(field.body(id).speed_x == Fixed());
    CHECK(field.body(id).speed_y == Fixed());
    CHECK(field.state.data.random.match_random == 0u);
}

TEST_CASE("a walking shot that climbs four pixels or more, or finds no way ahead, jumps", "[walking shot]") {
    struct Case {
        std::array<std::int32_t, 4> solid;
        bool jumps;
    };

    for (const Case& test : {Case{{101, 97, 256, 101}, true}, Case{{101, 98, 256, 101}, false},
                             Case{{162, 0, 163, 101}, true}, Case{{132, 0, 133, 101}, true}}) {
        INFO("solid from " << test.solid[0] << ", " << test.solid[1]);
        Field field;
        field.solid(test.solid[0], test.solid[1], test.solid[2], test.solid[3]);
        ShotConfig shot = walker();
        shot.bounce_explosion_push = 30;
        shot.bounce_explosion_size = 50;
        const ObjectId id = field.fire(shot);
        field.walk(id);
        CHECK((field.state.data.random.match_random != 0u) == test.jumps);
        // It ends where it walked to, whatever it probed.
        CHECK(field.body(id).x == px(102));
    }
}

TEST_CASE("where the ground ends a walking shot explodes, jumps or turns as its shot says", "[walking shot]") {
    struct Case {
        std::int32_t drop_degrees;
        std::int32_t stuck_degrees;
        std::int32_t state;
        bool jumps;
        std::int32_t direction_after;
    };

    for (const Case& test : {Case{-1, 0, 1, false, 1}, Case{45, 0, 0, true, 1}, Case{45, 1, 0, true, 1},
                             Case{0, 0, 0, false, 1}, Case{0, -1, 0, false, 1}}) {
        INFO("drop degrees " << test.drop_degrees << " stuck degrees " << test.stuck_degrees);
        Field field;
        field.state.landscape.mask = testing::empty_mask(256, 128);
        field.solid(0, 101, 101, 128);
        ShotConfig shot = walker();
        shot.bounce_directions = static_cast<std::uint32_t>(test.drop_degrees);
        shot.reflect_percent = 60;
        shot.bounce_explosion_push = test.stuck_degrees;
        shot.bounce_explosion_size = 50;
        const ObjectId id = field.fire(shot);
        field.walk(id);
        CHECK(field.body(id).state == test.state);
        CHECK(field.body(id).x == px(102));
        CHECK((field.state.data.random.match_random != 0u) == test.jumps);
        CHECK(field.block(id).direction == test.direction_after);
    }
}

TEST_CASE("a walking shot's jump times its sound by the frame", "[walking shot]") {
    struct Case {
        std::uint32_t frame;
        std::int32_t sound;
        std::int32_t timed;
    };

    for (const Case& test : {Case{26, 5, 26}, Case{25, 5, 0}, Case{26, 0, 0}}) {
        INFO("frame " << test.frame << " sound " << test.sound);
        Field field;
        field.state.data.frame.frame = test.frame;
        field.state.landscape.mask = testing::empty_mask(256, 128);
        field.solid(0, 101, 101, 128);
        ShotConfig shot = walker();
        shot.bounce_directions = 45;
        shot.reflect_percent = 60;
        shot.unknown_2 = test.sound;
        const ObjectId id = field.fire(shot);
        field.walk(id);
        CHECK(field.block(id).jump_sound_frame == test.timed);
    }

    // A stuck shot's jump times its own sound.
    Field field;
    field.state.data.frame.frame = 100;
    field.solid(101, 0, 256, 101);
    ShotConfig shot = walker();
    shot.bounce_explosion_push = 30;
    shot.bounce_explosion_size = 50;
    shot.bounce_explosion_variance = 3;
    const ObjectId id = field.fire(shot);
    field.walk(id);
    CHECK(field.block(id).jump_sound_frame == 100);
}

TEST_CASE("a walking shot below the water's surface is held a pixel above it and is stuck", "[walking shot]") {
    for (const std::int32_t degrees : {0, -1}) {
        INFO("stuck degrees " << degrees);
        Field field;
        field.state.data.frame.water_level = 90;
        ShotConfig shot = walker();
        shot.bounce_explosion_push = degrees;
        const ObjectId id = field.fire(shot);
        field.walk(id);
        CHECK(field.body(id).x == px(102));
        CHECK(field.body(id).y == px(89));
        CHECK(field.body(id).state == (degrees < 0 ? 1 : 0));
    }
}

TEST_CASE("a flying shot moves along its heading, faster in the air, and throws a flame above the water",
          "[walking shot]") {
    for (const std::int32_t water : {900, 50}) {
        INFO("water " << water);
        Field field;
        field.state.data.frame.water_level = water;
        const ObjectId id = field.fire(walker(), 100, 90);
        field.block(id).phase = WalkPhase::FLYING;
        field.walk(id);
        const std::int32_t speed = water == 900 ? 8 : 4;
        CHECK(field.body(id).speed_x == Fixed());
        CHECK(field.body(id).speed_y == px(-speed));
        CHECK(field.body(id).y == px(90 - speed));
        CHECK(field.state.data.random.secondary_random == (water == 900 ? after_secondary_draws(4) : 0u));

        // The flame, where it moves to, from the draws' start.
        if (water == 900) {
            CHECK(field.events.told<FlameSparked>() == std::vector{FlameSparked{.x = px(100), .y = px(90 - speed)}});
        } else {
            CHECK(field.events.told<FlameSparked>().empty());
        }

        // The manager's camera holds a frame (message CAMERA).
        CHECK(std::ranges::contains(field.events.told<CameraHold>(), CameraHold{.frames = -1}));
    }

    // A quarter turn flies it right.
    Field field;
    const ObjectId id = field.fire(walker(), 100, 90);
    field.block(id).phase = WalkPhase::FLYING;
    field.block(id).heading = 0x4000;
    field.walk(id);
    CHECK(field.body(id).x == px(108));
}

TEST_CASE("a flying shot explodes where it cannot move", "[walking shot]") {
    Field field;
    field.solid(100, 82, 101, 83);
    const ObjectId id = field.fire(walker(), 100, 90);
    field.block(id).phase = WalkPhase::FLYING;
    field.walk(id);
    CHECK(field.body(id).state == 1);
    CHECK(field.body(id).y == px(90));
}

TEST_CASE("from logic version 60 a flying shot's move stops at the ends of the range", "[walking shot]") {
    for (const std::int32_t version : {60, 59}) {
        INFO("logic version " << version);
        Field field;
        field.state.settings.logic_version = version;
        const ObjectId id = field.fire(walker(), 100, 90);
        field.block(id).phase = WalkPhase::FLYING;
        field.block(id).heading = 0x4000;
        field.body(id).x = Fixed::from_raw(std::numeric_limits<std::int32_t>::max() - 0x10000);
        field.walk(id);
        CHECK(field.body(id).x.raw() == (version >= 60 ? std::numeric_limits<std::int32_t>::max()
                                                       : std::numeric_limits<std::int32_t>::min() + 0x6FFFF));
        // Short of the end it moves as far as it flies.
        field.block(id).heading = 0xC000;
        field.body(id).x = px(-10);
        field.walk(id);
        CHECK(field.body(id).x == px(-18));
        field.block(id).heading = 0x4000;
        field.walk(id);
        CHECK(field.body(id).x == px(-10));
        // And the other way.
        field.block(id).heading = 0xC000;
        field.body(id).x = Fixed::from_raw(std::numeric_limits<std::int32_t>::min() + 0x10000);
        field.walk(id);
        CHECK(field.body(id).x.raw() == (version >= 60 ? std::numeric_limits<std::int32_t>::min()
                                                       : std::numeric_limits<std::int32_t>::max() - 0x6FFFF));
    }
}

TEST_CASE("a flying shot reaching the water lands if it collides with the water, else it dives", "[walking shot]") {
    Field field;
    field.state.data.frame.water_level = 88;
    const ObjectId diver = field.fire(walker(), 100, 92);
    field.block(diver).phase = WalkPhase::FLYING;
    field.block(diver).heading = 0x8000;
    field.walk(diver);
    // Its change of floating clears the flag before it is set; the panel of
    // team bars is kept out.
    CHECK(field.block(diver).skip_splash_camera == 1);
    CHECK(field.events.told<PanelKeptOut>().size() == 1u);
    CHECK(field.block(diver).phase == WalkPhase::FLYING);
    field.walk(diver);
    CHECK(field.block(diver).skip_splash_camera == 1);
    // Back above the water the flag is cleared.
    field.block(diver).heading = 0;
    field.body(diver).y = px(60);
    field.walk(diver);
    CHECK(field.block(diver).skip_splash_camera == 0);
    CHECK(field.events.told<PanelKeptOut>().size() == 2u);

    const ObjectId lander = field.fire(walker(), 120, 92);
    field.block(lander).phase = WalkPhase::FLYING;
    field.block(lander).heading = 0x8000;
    field.body(lander).collides_with |= WATER_LAYER;
    field.walk(lander);
    CHECK(field.block(lander).phase == WalkPhase::LANDED);
}

TEST_CASE("a walking shot's gas is released once its delay has run out", "[walking shot]") {
    Field field;
    ShotConfig shot = walker();
    shot.gas_delay_ms = 30;
    const ObjectId id = field.fire(shot);
    field.walk(id);
    CHECK(field.block(id).shot.gas_delay_ms == 10);
    CHECK(field.block(id).gas_released == 0);
    field.walk(id);
    CHECK(field.block(id).shot.gas_delay_ms == 0);
    CHECK(field.block(id).gas_released == 1);
    CHECK(field.state.unported.parts.empty());
    // A cloud of its strength and team, 4 pixels behind it and below, under
    // the launcher.
    field.block(id).shot.gas_strength = 7;
    field.block(id).direction = -1;
    const std::size_t before = field.state.objects.size();
    field.walk(id);
    REQUIRE(field.state.objects.size() == before + 1);
    const auto& node = *std::prev(field.state.objects.end());
    const auto* cloud = std::get_if<GasCloud>(&node.kind);
    REQUIRE(cloud != nullptr);
    CHECK(node.owner == field.launcher());
    CHECK(cloud->block.strength == 7);
    CHECK(cloud->block.team == 1);
    CHECK(cloud->block.x == field.body(id).x + px(4));
    CHECK(cloud->block.y == field.body(id).y + px(4));
    // Without the launcher it is unported.
    Field bare;
    const ObjectId lone = bare.fire(walker());
    bare.block(lone).gas_released = 1;
    bare.state.objects.get<EventListener>(bare.launcher()).keys.second = 0;
    bare.walk(lone);
    CHECK(bare.noted("a walking shot's gas without its launcher"));
    // Drowned, it gives off none.
    Field drowned;
    const ObjectId other = drowned.fire(walker());
    drowned.block(other).gas_released = 1;
    drowned.block(other).drowned_handled = 1;
    drowned.walk(other);
    CHECK(drowned.state.unported.parts.empty());
}

TEST_CASE("the fire key takes a walking shot into the air with its team told", "[walking shot]") {
    for (const std::int32_t team : {1, 0}) {
        INFO("team " << team);
        Field field;
        ShotConfig shot = walker();
        shot.hits = 0x10;
        shot.bounce_percent = 0x200;  // its layers in the air
        LaunchParams launch{};
        launch.team = team;
        launch.worm = 1;
        launch.x = px(100);
        launch.y = px(100);
        const ObjectId id = field.fire(shot, launch);
        field.body(id).speed_x = px(1);
        field.block(id).heading = 77;
        field.run<take_off>(id);
        CHECK(field.block(id).phase == WalkPhase::FLYING);
        CHECK(field.body(id).settle_hold == 1);
        CHECK(field.body(id).speed_x == Fixed());
        CHECK(field.block(id).heading == 0);
        CHECK(field.events.told<ShotSpun>() == std::vector{ShotSpun{.shot = id, .from_zero = true}});
        CHECK(field.body(id).collides_with == 0x210u);
        CHECK(field.team(1).block.walking_shots == team);
    }
}

TEST_CASE("a flying shot lands with a third of its speed, facing the way it flew", "[walking shot]") {
    struct Case {
        std::int32_t heading;
        std::int32_t direction;
    };

    for (const Case& test : {Case{0x9000, -1}, Case{0x11000, 1}, Case{0x7FFF, 1}}) {
        INFO("heading " << test.heading);
        Field field;
        ShotConfig shot = walker();
        shot.hits = 0x10;
        const ObjectId id = field.fire(shot);
        field.block(id).phase = WalkPhase::FLYING;
        field.block(id).heading = test.heading;
        field.body(id).settle_hold = 1;
        field.body(id).speed_x = px(9);
        field.body(id).speed_y = Fixed::from_raw(-7);
        field.run<land>(id);
        CHECK(field.block(id).phase == WalkPhase::LANDED);
        CHECK(field.body(id).settle_hold == 0);
        CHECK(field.body(id).speed_x == px(3));
        CHECK(field.body(id).speed_y == Fixed::from_raw(-2));
        CHECK(field.block(id).direction == test.direction);
        CHECK(field.body(id).collides_with == (0x10u | layer_bit(Layer::LANDSCAPE)));
        CHECK(field.team(1).block.walking_shots == -1);
        CHECK(field.team(1).transient.stopped_shots == 1);
        CHECK(field.team(2).transient.stopped_shots == 0);
    }

    // A shot of no team tells none.
    Field field;
    LaunchParams launch{};
    launch.x = px(100);
    launch.y = px(100);
    const ObjectId id = field.fire(walker(), launch);
    field.run<land>(id);
    CHECK(field.team(1).transient.stopped_shots == 0);
}

TEST_CASE("a walking shot takes the crates it touches for its worm's alliance", "[walking shot]") {
    for (const std::int32_t version : {434, 433}) {
        INFO("logic version " << version);
        Field field;
        field.state.settings.logic_version = version;
        const ObjectId first = field.drop(Weapon::BAZOOKA, 100, 100);
        const ObjectId second = field.drop(Weapon::GRENADE, 101, 100);
        const ObjectId id = field.fire(walker(), 100, 99);
        field.run<collect_crates_in_flight>(id);
        CHECK(field.state.objects.at(first).removed);
        CHECK(field.state.objects.at(second).removed == (version >= 434));
        CHECK(field.count(0, Weapon::BAZOOKA) == 1);
        CHECK(field.count(1, Weapon::BAZOOKA) == 0);
    }
}

TEST_CASE("a shot of no team takes no crates, and one of no worm is not ported", "[walking shot]") {
    for (const auto& [team, worm] : {std::pair{0, 1}, std::pair{1, 0}, std::pair{1, 9}}) {
        INFO("team " << team << " worm " << worm);
        Field field;
        const ObjectId crate = field.drop(Weapon::BAZOOKA, 100, 100);
        LaunchParams launch{};
        launch.team = team;
        launch.worm = worm;
        launch.x = px(100);
        launch.y = px(99);
        const ObjectId id = field.fire(walker(), launch);
        field.run<collect_crates_in_flight>(id);
        CHECK_FALSE(field.state.objects.at(crate).removed);
        CHECK(field.noted("a walking shot of no worm of its team, taking crates in flight") == (team != 0));
    }
}

TEST_CASE("between logic versions 210 and 484 a Double Time adds a share of the shot's fuse", "[walking shot]") {
    struct Case {
        std::int32_t version;
        std::uint8_t limit;
        std::int32_t taken_before;
        std::int32_t fuse_after;
        std::int32_t taken_after;
    };

    for (const Case& test :
         {Case{300, 0, 0, 2000, 1}, Case{300, 0, 1, 1500, 2}, Case{300, 2, 1, 1500, 2}, Case{300, 1, 1, 1000, 1},
          Case{484, 0, 0, 1000, 0}, Case{209, 0, 0, 1000, 0}, Case{210, 0, 0, 2000, 1}}) {
        INFO("logic version " << test.version << " limit " << int{test.limit} << " taken " << test.taken_before);
        Field field;
        field.state.settings.logic_version = test.version;
        field.state.settings.utility_turn_limit = test.limit;
        field.drop(Weapon::DOUBLE_TIME, 100, 100);
        const ObjectId id = field.fire(walker(), 100, 99);
        field.block(id).fuse_left_ms = 1000;
        field.block(id).double_times_taken = test.taken_before;
        field.run<collect_crates_in_flight>(id);
        CHECK(field.block(id).fuse_left_ms == test.fuse_after);
        CHECK(field.block(id).double_times_taken == test.taken_after);
    }

    // A count that wraps to zero is the division WA.exe faults on.
    Field field;
    field.state.settings.logic_version = 300;
    field.drop(Weapon::DOUBLE_TIME, 100, 100);
    const ObjectId id = field.fire(walker(), 100, 99);
    field.block(id).double_times_taken = -1;
    field.run<collect_crates_in_flight>(id);
    CHECK(field.noted("a division WA.exe faults on (a Double Time's share of a fuse)"));
}

TEST_CASE("a shot of delivery 5 takes crates as its whole flight, and a walking shot at its frame", "[walking shot]") {
    for (const Flight flight : {Flight::UNKNOWN_5, Flight::WALKING}) {
        INFO("flight " << std::to_underlying(flight));
        Field field;
        const ObjectId crate = field.drop(Weapon::BAZOOKA, 100, 100);
        ShotConfig shot = walker();
        shot.flight = flight;
        const ObjectId id = field.fire(shot, 100, 99);
        field.deliver(id, Message{.id = MessageId::FRAME});
        CHECK(field.state.objects.at(crate).removed);
        CHECK(field.state.unported.parts.empty());
    }
}

TEST_CASE("a walking shot's jump plays its sound as its own, at most every 25 frames", "[walking shot]") {
    for (const std::uint32_t frame : {26U, 25U}) {
        INFO("frame " << frame);
        Field field;
        field.state.data.frame.frame = frame;
        field.state.landscape.mask = testing::empty_mask(256, 128);
        field.solid(0, 101, 101, 128);
        ShotConfig shot = walker();
        shot.bounce_directions = 45;
        shot.reflect_percent = 60;
        shot.unknown_2 = 0x10005;
        const ObjectId id = field.fire(shot);
        field.events.events.clear();
        field.walk(id);
        const auto started = field.events.told<SoundStarted>();
        REQUIRE(started.size() == (frame == 26U ? 1U : 0U));

        if (started.empty()) {
            continue;
        }

        CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample{5}});
        CHECK(started[0].loop);
        CHECK(started[0].priority == 0);
        CHECK(started[0].volume == px(1));
        CHECK(started[0].slot == SoundSlot{.owner = id, .field = ENTITY_SOUND_FIELD});
        CHECK(started[0].source.object == id);
    }
}

TEST_CASE("a walking shot's take-off queues its sound and starts its loop in the air", "[walking shot]") {
    for (const bool sounds : {true, false}) {
        INFO("sounds " << sounds);
        Field field;
        ShotConfig shot = walker();

        if (sounds) {
            shot.take_off_sound = 7;
            shot.air_sound = 0x1004D;
        }

        const ObjectId id = field.fire(shot);
        field.events.events.clear();
        field.run<take_off>(id);
        const auto queued = field.events.told<SoundQueued>();
        const auto started = field.events.told<SoundStarted>();
        REQUIRE(queued.size() == (sounds ? 1U : 0U));
        REQUIRE(started.size() == (sounds ? 1U : 0U));

        if (!sounds) {
            continue;
        }

        CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample{7}});
        CHECK(queued[0].priority == 5);
        CHECK(queued[0].source.object == id);
        CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample{0x4D}});
        CHECK(started[0].loop);
        CHECK(started[0].retry_while_silent);
        CHECK(started[0].priority == 4);
        CHECK(started[0].slot == SoundSlot{.owner = id, .field = 1});
    }
}

TEST_CASE("a landing stops a walking shot's loop in the air, if it has one", "[walking shot]") {
    for (const std::int32_t air : {0x1004D, 0}) {
        INFO("air sound " << air);
        Field field;
        ShotConfig shot = walker();
        shot.air_sound = air;
        const ObjectId id = field.fire(shot);
        field.block(id).phase = WalkPhase::FLYING;
        field.events.events.clear();
        field.run<land>(id);
        const auto stopped = field.events.told<SoundStopped>();
        CHECK(stopped.size() == (air != 0 ? 1U : 0U));

        if (!stopped.empty()) {
            CHECK(stopped[0].slot == SoundSlot{.owner = id, .field = 1});
        }
    }
}

TEST_CASE("a flying shot's loop changes under the water and back above it", "[walking shot]") {
    for (const std::int32_t air : {0x1004D, 0}) {
        INFO("air sound " << air);
        Field field;
        field.state.data.frame.water_level = 88;
        ShotConfig shot = walker();
        shot.air_sound = air;
        const ObjectId id = field.fire(shot, 100, 92);
        field.block(id).phase = WalkPhase::FLYING;
        field.block(id).heading = 0x8000;
        field.events.events.clear();
        field.walk(id);  // dives
        field.walk(id);  // stays under
        auto started = field.events.told<SoundStarted>();
        REQUIRE(started.size() == (air != 0 ? 1U : 0U));

        if (air != 0) {
            CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::UNDER_WATER_LOOP});
            CHECK(started[0].loop);
            CHECK(started[0].slot == SoundSlot{.owner = id, .field = 1});
        }

        field.events.events.clear();
        field.block(id).heading = 0;
        field.body(id).y = px(60);
        field.walk(id);  // comes out
        field.walk(id);  // stays out
        started = field.events.told<SoundStarted>();
        REQUIRE(started.size() == (air != 0 ? 1U : 0U));

        if (air != 0) {
            CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample{0x4D}});
        }
    }
}
