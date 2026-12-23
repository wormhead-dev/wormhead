// SPDX-License-Identifier: GPL-3.0-or-later
// A weapon's shot in flight: its launch, its frame and the
// messages it takes, its destruction and its hits.
#include <weapons/projectile.hh>
#include <weapons/weapon_settings.hh>
#include <world/entities.hh>
#include <world/explosions.hh>
#include <world/line.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/local_request.hh>
#include <wh/sim/events/shown_only.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::PIXEL_SHAPE;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

constexpr std::uint32_t WATER_LAYER = 0x400000;  // the water's world list as a collision layer bit
constexpr std::uint32_t SPARKLES = 0x40000000;   // a shot's extra layer bit 30 makes it throw sparks
constexpr std::int32_t STEER_STEP = 0x5B0;
constexpr MessageId FIRE_KEY = MessageId::DETONATE;
constexpr MessageId TURN_LEFT_KEY = MessageId::STEER_LEFT;
constexpr MessageId TURN_RIGHT_KEY = MessageId::STEER_RIGHT;
constexpr MessageId FUSE_MESSAGE = MessageId::TURN_TIME_EXTENDED;

template <typename T>
std::array<std::uint8_t, sizeof(T)> bytes_of(const T& value) {
    return std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
}

// Changes a weapon's shots.
template <typename Change>
void change_shots(WeaponDef& weapon, Change change) {
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) { change(launch.shots); });
}

// The match generator after `count` draws on frame 0, and the secondary one
// after `count` draws from 0.
std::uint32_t after_match_draws(std::uint32_t seed, int count) {
    wh::math::MatchRandom random(seed);

    for (int draw = 0; draw < count; ++draw) {
        random.next(0);
    }

    return random.state();
}

std::uint32_t after_secondary_draws(int count) {
    wh::math::Lcg random;

    for (int draw = 0; draw < count; ++draw) {
        random.next();
    }

    return random.state();
}

// A shot that bounces (delivery 2) on a fuse of three seconds: it explodes on
// nothing, keeps its speed, falls with the whole gravity, feels no wind, does
// not wobble, leaves no trail and makes no explosion.
ShotConfig fused_shot() {
    ShotConfig shot{};
    shot.fuse_ms = 3000;
    shot.flight = Flight::BALLISTIC;
    shot.bounce_percent = 50;
    shot.friction_percent = 50;
    shot.speed_percent = 100;
    shot.gravity_percent = 100;
    return shot;
}

// A weapon with the one-pixel collision shape whose shot is `first` and, for
// the later shots of a cycle, `second`; its fragments are of kind `fragments`.
WeaponDef weapon_of(const ShotConfig& first, const ShotConfig& second = {}, std::int32_t fragments = 0) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::AIMED;
    weapon.options = 3;
    weapon.parameter = static_cast<std::int32_t>(PIXEL_SHAPE);
    change_shots(weapon, [&](ShotSet& shots) {
        shots.first_shot = first;
        shots.fragments = {fragments};
        shots.second_shot = second;
    });
    return weapon;
}

// Team 1's worm 1 fires from pixel (x, y), at rest, with its bounce setting at
// 30 percent and its fuse at two seconds.
LaunchParams launch_at(std::int32_t x, std::int32_t y) {
    LaunchParams launch{};
    launch.team = 1;
    launch.worm = 1;
    launch.x = px(x);
    launch.y = px(y);
    launch.bounce = 30;
    launch.fuse_ms = 2000;
    return launch;
}

// What a shot needs around it: the listener the projectiles go under
// (registry keys (0, 25)), passing on only the messages from 98 up, entity
// handle 9 free, the scheme's friction at 1.0, a map 1920 pixels wide whose
// sides are 2000 pixels from its middle, and teams 1 and 2, each with its
// worm in play.
class Range : public TestWorld {
public:
    Range() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = 25};
        launcher = state.objects.add(root, listener);
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slot_count = 1;
        state.settings.entity_friction = 0x10000;
        state.setup.map_width = 1920;
        state.setup.side_limit = 2000;
        state.data.teams.teams[0].active_worm = 1;
        state.data.teams.teams[1].active_worm = 1;
    }

    ObjectId launcher = NO_OBJECT;

    // Team 1's worm fires: the projectile, or no_object when none was made.
    ObjectId fire(const WeaponDef& weapon, const LaunchParams& launch) {
        const std::size_t before = state.objects.size();
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_projectile(delivery, weapon, launch); });
        return state.objects.size() > before ? std::prev(state.objects.end())->id : NO_OBJECT;
    }

    Projectile& projectile(ObjectId id) { return state.objects.get<Projectile>(id); }

    ProjectileBlock& block(ObjectId id) { return projectile(id).block; }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void send(ObjectId id, MessageId message_id, const Payload& payload) {
        deliver(id, Message{.id = message_id, .payload = payload, .size = PAYLOAD_SIZE});
    }

    bool hit(ObjectId id, ObjectId other, HitSide direction) {
        bool counted = false;
        with_delivery([&](MatchDelivery& delivery) { counted = confirm_hit(delivery, id, other, direction); });
        return counted;
    }

    // The listener passes explosions on too, so that one projectile can feel
    // another's.
    void pass_explosions() {
        state.objects.get<EventListener>(launcher).passes[static_cast<std::size_t>(MessageId::EXPLOSION)] = 1;
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

// An explosion of `strength` ten pixels below pixel (20, 10).
Payload blast_below(std::int32_t reports, std::int32_t strength) {
    return payload_of({1, px(20).raw(), px(20).raw(), 100, strength, reports, 0});
}

}  // namespace

TEST_CASE("a launched projectile joins the world under its launcher with its weapon's settings", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.hits = layer_bit(Layer::STANDING_WORMS);
    shot.extra_layers = layer_bit(Layer::GRAVESTONES);
    shot.delay_ms = 400;
    shot.speed_percent = 90;
    shot.wind_percent = 25;
    shot.gravity_percent = 200;
    ShotConfig second = fused_shot();
    second.sprite = 7;
    WeaponDef weapon = weapon_of(shot, second, 2);
    change_shots(weapon, [](ShotSet& shots) {
        shots.fixed_power_percent = 50;  // skips the charge
        shots.fuse_ticks = 1;            // the fuse's last moments tick
    });
    LaunchParams launch = launch_at(20, 10);
    launch.speed_x = px(2);
    launch.speed_y = px(-3);
    const ObjectId id = range.fire(weapon, launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.state.objects.at(id).owner == range.launcher);
    CHECK(range.state.world.entities.slots().back() == id);
    CHECK(range.state.world.layers[15].slots().back() == id);

    const ProjectileBlock& block = range.block(id);
    CHECK(bytes_of(block.launch) == bytes_of(launch));
    CHECK(block.shape == 2);
    CHECK(block.fixed_power_percent == 50);
    CHECK(block.fuse_ticks == 1);
    CHECK(bytes_of(block.first_shot) == bytes_of(shot));
    CHECK(bytes_of(block.second_shot) == bytes_of(second));
    CHECK(block.fragments == std::array<std::int32_t, 7>{2});
    CHECK(bytes_of(block.shot) == bytes_of(shot));
    CHECK(block.just_launched == 1);
    CHECK(block.direction == 1);
    CHECK(block.fuse_left_ms == 3000);
    CHECK(block.delay_left == 400);
    CHECK(block.team_told == 0);
    CHECK(block.double_times_taken == 0);
    // Its sprite's spin from where it starts: (20 + 10) * 65536 / 256 = 7680,
    // a twentieth of it, on top of 1.0.
    CHECK(block.spin_rate == 0x10000 + 384);

    const EntityBlock& entity = range.projectile(id).entity.block;
    CHECK(entity.layer == Layer::PROJECTILES);
    CHECK(entity.shape == 2u);
    CHECK(entity.x == px(20));
    CHECK(entity.y == px(10));
    CHECK(entity.speed_x == px(2));
    CHECK(entity.speed_y == px(-3));
    CHECK(entity.mass == px(1));
    // In the world it collides with what its shot hits and its extra layers.
    CHECK(entity.collides_with == (layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::GRAVESTONES)));
    CHECK(entity.bounce_x == Fixed::from_raw(0x9999));
    CHECK(entity.bounce_y == Fixed::from_raw(0x8000));  // 50 percent
    CHECK(entity.friction == Fixed::from_raw(0x8000));  // 50 percent of the scheme's 1.0
    CHECK(entity.speed_scale == Fixed::from_raw(58982));
    CHECK(entity.wind_scale == Fixed::from_raw(0x4000));
    CHECK(entity.gravity_scale == px(2));
    CHECK(entity.targetable == 1u);
    // It starts resting unless the scheme wakes it.
    CHECK(entity.resting == -1);

    CHECK(range.state.transient.weapon_load == 7);
    CHECK(block.handle_slot == 9);
    CHECK(range.state.data.handles.free_slot_count == 0u);
    CHECK(range.state.data.handles.next_handle == 1u);
    // Every team hears that a weapon was launched (message PROJECTILE_LAUNCHED).
    CHECK(range.team(1).block.busy == 1);
    CHECK(range.team(2).block.busy == 1);
    CHECK(range.state.data.frame.physics_countdown == 12);
    CHECK(range.state.transient.lose_control_timer == 12);
    CHECK(range.state.data.random.match_random == 0u);
    CHECK(range.state.unported.parts.empty());
}

TEST_CASE("a projectile starts awake when the scheme says so", "[projectile]") {
    Range range;
    range.state.settings.projectiles_start_awake = true;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.projectile(id).entity.block.resting == 0);
}

TEST_CASE("nothing is launched while the weapons in flight weigh too much", "[projectile]") {
    for (const std::int32_t version : {59, 60}) {
        INFO("logic version " << version);
        Range range;
        range.state.settings.logic_version = version;
        range.state.transient.weapon_load = 694;
        const std::size_t objects = range.state.objects.size();
        CHECK(range.fire(weapon_of(fused_shot()), launch_at(20, 10)) == NO_OBJECT);
        CHECK(range.state.objects.size() == objects);
        CHECK(range.state.transient.weapon_load == 694);
        CHECK(range.state.data.handles.free_slot_count == 1u);
        // Before logic version 60 the match also shows a message.
        CHECK(range.state.data.random.game_state == (version < 60 ? GameState::FAULT : GameState::PLAYING));
    }

    // A load of exactly 700 still flies.
    Range range;
    range.state.transient.weapon_load = 693;
    CHECK(range.fire(weapon_of(fused_shot()), launch_at(20, 10)) != NO_OBJECT);
    CHECK(range.state.transient.weapon_load == 700);
}

TEST_CASE("a projectile is not made without the object it goes under", "[projectile]") {
    Range range;
    range.state.objects.remove(range.launcher);
    const std::size_t objects = range.state.objects.size();
    CHECK(range.fire(weapon_of(fused_shot()), launch_at(20, 10)) == NO_OBJECT);
    CHECK(range.state.objects.size() == objects);
    CHECK(range.noted("a projectile without its launcher"));
    CHECK(range.state.transient.weapon_load == 0);
    CHECK(range.state.data.handles.free_slot_count == 1u);
    CHECK(range.team(1).block.busy == 0);
}

TEST_CASE("a later shot of a cycle flies the second shot, its sprite moved along the cycle", "[projectile]") {
    ShotConfig second = fused_shot();
    second.fuse_ms = 1500;
    second.sprite = 100;
    second.cycle_length = 3;
    const WeaponDef weapon = weapon_of(fused_shot(), second);

    // The shot's place is its number in the cycle less one, modulo the length.
    for (const auto& [cycle, sprite] : {std::pair{1, 100}, std::pair{3, 102}, std::pair{5, 101}}) {
        INFO("cycle " << cycle);
        Range range;
        LaunchParams launch = launch_at(20, 10);
        launch.cycle = cycle;
        const ObjectId id = range.fire(weapon, launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.block(id).shot.sprite == sprite);
        CHECK(range.block(id).second_shot.sprite == 100);
        CHECK(range.block(id).fuse_left_ms == 1500);
    }

    // Cycle 0, a single shot or the first of a cycle, flies the first shot.
    Range range;
    const ObjectId id = range.fire(weapon, launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.block(id).fuse_left_ms == 3000);
}

TEST_CASE("a cycle without a length is the division WA.exe faults on", "[projectile]") {
    ShotConfig second = fused_shot();
    second.sprite = 100;
    Range range;
    LaunchParams launch = launch_at(20, 10);
    launch.cycle = 2;
    const ObjectId id = range.fire(weapon_of(fused_shot(), second), launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.noted("a division WA.exe faults on (a shot's place in its cycle)"));
    CHECK(range.block(id).shot.sprite == 100);
}

TEST_CASE("a shot with a detonator arms its team's, if it has a team", "[projectile]") {
    ShotConfig shot = fused_shot();
    shot.detonation = Detonation::EXPLODES;
    Range range;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.block(id).team_told == 1);
    // Message DETONATOR_ARMED reaches only the firing team.
    CHECK(range.team(1).block.detonators_out == 1);
    CHECK(range.team(2).block.detonators_out == 0);

    Range unowned;
    LaunchParams launch = launch_at(20, 10);
    launch.team = 0;
    const ObjectId nobodys = unowned.fire(weapon_of(shot), launch);
    REQUIRE(nobodys != NO_OBJECT);
    CHECK(unowned.block(nobodys).team_told == 0);
    CHECK(unowned.team(1).block.detonators_out == 0);
    // Nor is its launch announced.
    CHECK(unowned.team(1).block.busy == 0);
}

TEST_CASE("a shot without a fuse takes the worm's, and a bouncing one without a bounce the worm's", "[projectile]") {
    struct Case {
        Flight flight;
        std::int32_t bounce;
        std::int32_t kept;
    };

    for (const Case& test : {Case{Flight::BALLISTIC, 0, 30}, Case{Flight::UNKNOWN_5, 0, 30},
                             Case{Flight::BALLISTIC, 40, 40}, Case{Flight::HOMING, 0, 0}}) {
        INFO("flight " << std::to_underlying(test.flight) << " bounce " << test.bounce);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = test.flight;
        shot.bounce_percent = test.bounce;
        shot.fuse_ms = 0;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        CHECK(range.block(id).shot.fuse_ms == 2000);
        CHECK(range.block(id).fuse_left_ms == 2000);
        CHECK(range.block(id).shot.bounce_percent == test.kept);
        // The first shot keeps what the weapon says.
        CHECK(range.block(id).first_shot.fuse_ms == 0);
    }
}

TEST_CASE("before logic version 210 a projectile starts with 0x8000 Double Times taken and 8 in the next field",
          "[projectile]") {
    for (const std::int32_t version : {209, 210}) {
        INFO("logic version " << version);
        Range range;
        range.state.settings.logic_version = version;
        const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        CHECK(range.block(id).double_times_taken == (version < 210 ? 0x8000 : 0));
        CHECK(range.block(id).unknown_2 == (version < 210 ? 8 : 0));
    }
}

TEST_CASE("a bouncing shot's friction is its share of the scheme's", "[projectile]") {
    for (const Flight flight : {Flight::BALLISTIC, Flight::UNKNOWN_5}) {
        INFO("flight " << std::to_underlying(flight));
        ShotConfig shot = fused_shot();
        shot.flight = flight;
        shot.bounce_percent = 30;
        // Half the scheme's friction of 1.0.
        Range range;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        CHECK(range.projectile(id).entity.block.friction == Fixed::from_raw(0x8000));
        CHECK(range.projectile(id).entity.block.bounce_y == Fixed::from_raw(19660));  // 30 percent
        // Or half the scheme's friction percent, 80: 40 percent.
        Range by_percent;
        by_percent.state.settings.friction_from_percent = true;
        by_percent.state.settings.friction_percent = 80;
        const ObjectId other = by_percent.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(other != NO_OBJECT);
        CHECK(by_percent.projectile(other).entity.block.friction == Fixed::from_raw(26214));
    }
}

TEST_CASE("a walking shot faces its run and neither bounces nor rubs", "[projectile]") {
    for (const auto& [speed, direction] : {std::pair{-1, -1}, std::pair{0, 1}, std::pair{1, 1}}) {
        INFO("speed " << speed);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = Flight::WALKING;
        shot.bounce_percent = 40;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(speed);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.block(id).direction == direction);
        CHECK(range.projectile(id).entity.block.bounce_y == Fixed());
        CHECK(range.projectile(id).entity.block.friction == Fixed());
    }
}

TEST_CASE("once in the world a projectile collides with its delivery's layers", "[projectile]") {
    struct Case {
        Flight flight;
        std::uint32_t layers;
    };

    // It hits worms (list 2), and its extra layer is the gravestones' (13).
    const std::uint32_t hits = layer_bit(Layer::STANDING_WORMS);
    const std::uint32_t extra = layer_bit(Layer::GRAVESTONES);
    for (const Case& test : {Case{Flight::NONE, hits | layer_bit(Layer::LANDSCAPE)}, Case{Flight::HOMING, hits},
                             Case{Flight::BALLISTIC, hits | extra}, Case{Flight::WALKING, hits | extra},
                             Case{Flight::BURROWING, hits | WATER_LAYER | layer_bit(Layer::LANDSCAPE)},
                             Case{Flight::UNKNOWN_5, hits | extra}}) {
        INFO("flight " << std::to_underlying(test.flight));
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = test.flight;
        shot.hits = hits;
        shot.extra_layers = extra;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        CHECK(range.projectile(id).entity.block.collides_with == test.layers);
        // Only a burrowing shot cuts a hole, here without the cut's shape.
        CHECK(range.noted("a landscape cut shape the game data did not give, as the land is cut") ==
              (test.flight == Flight::BURROWING));
    }
}

TEST_CASE("a burrowing shot cuts its hole where it starts, its shape tried where it is not yet placed",
          "[projectile]") {
    // occupied: something beside the spot 1024 pixels above the map where
    // the entity is before it is placed (what overlaps the spot itself is
    // passed over); blocked: landscape beside its start.
    for (const auto& [occupied, blocked] : {std::pair{false, false}, std::pair{false, true}, std::pair{true, true}}) {
        CAPTURE(occupied, blocked);
        Range range;
        range.state.landscape.mask = testing::empty_mask(64, 64);
        range.state.landscape.clip_right = 64;
        range.state.landscape.clip_bottom = 64;
        range.state.setup.landscape_cuts[1] = testing::solid_shape(1, 1);
        range.state.setup.shapes[4] = testing::solid_shape(3, 3);
        range.solid(20, 10, 21, 11);

        if (blocked) {
            range.solid(21, 11, 22, 12);
        }

        ShotConfig shot = fused_shot();
        shot.flight = Flight::BURROWING;
        shot.bounce_percent = 40;
        shot.hits = layer_bit(Layer::GRAVESTONES);

        if (occupied) {
            static_cast<void>(range.add_stone(1, -1024));
        }

        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(-1);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        // The hole under its start is cut.
        CHECK_FALSE(landscape_solid(range.state, 20, 10));
        // Its burrowing shape does not fit beside the landscape: it explodes
        // where it starts.
        CHECK(range.gone(id) == (blocked && !occupied));

        if (range.gone(id)) {
            continue;
        }

        const EntityBlock& entity = range.projectile(id).entity.block;
        CHECK((entity.shape == 4U) == !occupied);
        CHECK(range.block(id).direction == -1);
        CHECK(entity.bounce_x == Fixed());
        CHECK(entity.bounce_y == Fixed());
        CHECK(entity.friction == Fixed());
        CHECK(entity.speed_x == px(-1));
        CHECK(entity.y == px(10));
    }
}

TEST_CASE("a burrowing shot of a second cycle jumps out 8 pixels higher, 2 its way and 8 up a frame", "[projectile]") {
    for (const std::int32_t speed : {3, -3}) {
        CAPTURE(speed);
        Range range;
        range.state.setup.landscape_cuts[1] = testing::solid_shape(1, 1);
        ShotConfig shot = fused_shot();
        shot.flight = Flight::BURROWING;
        LaunchParams launch = launch_at(20, 30);
        launch.speed_x = px(speed);
        launch.cycle = 1;
        // A later shot of the cycle is the weapon's second.
        const ObjectId id = range.fire(weapon_of(fused_shot(), shot), launch);
        REQUIRE(id != NO_OBJECT);
        const EntityBlock& entity = range.projectile(id).entity.block;
        CHECK(entity.y == px(22));
        CHECK(entity.speed_x == px(speed < 0 ? -2 : 2));
        CHECK(entity.speed_y == px(-8));
    }
}

TEST_CASE("a projectile launched inside the landscape explodes where it starts and is gone", "[projectile]") {
    Range range;
    range.solid(20, 10, 21, 11);
    ShotConfig shot = fused_shot();
    shot.explosion_size = 20;
    shot.explosion_drop_percent = 50;
    shot.explosion_push_percent = 100;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.gone(id));
    CHECK_FALSE(range.state.world.entities.index_of(id).has_value());
    CHECK_FALSE(range.state.world.layers[15].index_of(id).has_value());
    // The manager keeps where the explosion was: 50 * 20 / 200 = 5 pixels
    // below the shot.
    CHECK(range.manager().turn.active_worm_x == px(20));
    CHECK(range.manager().turn.active_worm_y == px(15));
    // The draw that varies the explosion's size.
    CHECK(range.state.data.random.match_random == after_match_draws(0, 1));
    // From logic version 266 it holds the physics.
    CHECK(range.state.data.frame.physics_countdown == 12);
    // Its weight, its handle and the teams' counts are given back.
    CHECK(range.state.transient.weapon_load == 0);
    CHECK(range.state.data.handles.free_slot_count == 1u);
    CHECK(range.team(1).block.busy == 0);
    CHECK(range.team(2).block.busy == 0);
}

TEST_CASE("a launch explosion holds the physics only while the participants' cluster-drop rule is clear",
          "[projectile]") {
    // The rule is the participants' (set from logic version 52 to 265, and
    // below 52 as their builds say), whatever the match's logic version.
    for (const std::int32_t version : {265, 52, 51, 2}) {
        for (const std::uint8_t rule : {std::uint8_t{0}, std::uint8_t{1}}) {
            INFO("logic version " << version << ", rule " << int{rule});
            Range range;
            range.state.settings.logic_version = version;
            range.state.setup.cluster_drop_keeps_countdown = rule;
            range.solid(20, 10, 21, 11);
            const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
            REQUIRE(id != NO_OBJECT);
            CHECK(range.gone(id));
            CHECK(range.state.data.frame.physics_countdown == (rule == 0 ? 12 : 0));
            CHECK(range.state.unported.parts.empty());
        }
    }
}

TEST_CASE("a shot's explosion is varied by a draw and lands lower by its drop", "[projectile]") {
    Range range;
    range.pass_explosions();
    // A projectile the wind moves feels every explosion; at its centre it
    // takes the whole strength.
    ShotConfig watching = fused_shot();
    watching.wind_percent = 100;
    const ObjectId watcher = range.fire(weapon_of(watching), launch_at(20, 20));
    REQUIRE(watcher != NO_OBJECT);
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 0;
    shot.explosion_size = 100;
    shot.explosion_size_variance = 10;
    shot.explosion_drop_percent = 20;  // 20 * 100 / 200 = 10 pixels
    LaunchParams launch = launch_at(20, 10);
    launch.fuse_ms = 0;
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    // No fuse: it explodes at its first frame, 10 pixels lower.
    range.frame(id);
    CHECK(range.gone(id));
    CHECK(range.manager().turn.active_worm_y == px(20));
    // The draw's low byte, 0x5F, takes 95 / 255 of the 20 between the
    // variance's two ends: 3 above the low end, 100 - 10.
    CHECK(range.projectile(watcher).entity.block.impulse_total == 93);
    CHECK_FALSE(range.gone(watcher));
}

TEST_CASE("a shot without an explosion still draws its size, and may scatter fragments", "[projectile]") {
    struct Case {
        std::int32_t fragments;
        std::int32_t cycle;
        std::string_view note;
    };

    ShotConfig second = fused_shot();
    second.cycle_length = 1;

    for (const Case& test :
         {Case{1, 0, ""}, Case{3, 0, ""}, Case{2, 0, "a fire without its listener"},
          Case{2, 1, "a fire without its listener"}, Case{1, 1, ""}, Case{3, 2, ""}, Case{0, 0, ""}}) {
        INFO("fragments " << test.fragments << " cycle " << test.cycle);
        Range range;
        range.solid(20, 10, 21, 11);
        LaunchParams launch = launch_at(20, 10);
        launch.cycle = test.cycle;
        const ObjectId id = range.fire(weapon_of(fused_shot(), second, test.fragments), launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.gone(id));
        CHECK(range.manager().turn.active_worm_y == Fixed());
        CHECK(range.state.data.random.match_random == after_match_draws(0, 1));

        // The later shots of a cycle leave the fragments of kinds 1 and 3 out.
        if (test.note.empty()) {
            CHECK(range.state.unported.parts.empty());
        } else {
            CHECK(range.noted(test.note));
        }
    }
}

TEST_CASE("a projectile below the map's bottom is gone and its weapon is done with it", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.detonation = Detonation::EXPLODES;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 1000));
    REQUIRE(id != NO_OBJECT);
    REQUIRE(range.team(1).block.detonators_out == 1);
    range.state.data.frame.physics_countdown = 0;
    range.frame(id);
    CHECK(range.gone(id));
    CHECK_FALSE(range.state.world.entities.index_of(id).has_value());
    CHECK(range.state.data.frame.physics_countdown == 12);
    CHECK(range.state.transient.weapon_load == 0);
    CHECK(range.state.data.handles.free_slot_count == 1u);
    // Message PROJECTILE_GONE to every team, and DETONATOR_GONE to its own: its detonator is gone.
    CHECK(range.team(1).block.busy == 0);
    CHECK(range.team(2).block.busy == 0);
    CHECK(range.team(1).block.detonators_out == 0);
    // It went without an explosion.
    CHECK(range.state.data.random.match_random == 0u);
    CHECK(range.state.unported.parts.empty());
}

TEST_CASE("a homing projectile goes 128 pixels further below the map", "[projectile]") {
    for (const auto& [y, gone] : {std::pair{1127, false}, std::pair{1128, true}}) {
        INFO("y " << y);
        Range range;
        const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, y));
        REQUIRE(id != NO_OBJECT);
        range.block(id).homing_started = 1;
        range.frame(id);
        CHECK(range.gone(id) == gone);
    }
}

TEST_CASE("a walking shot that is gone lands first, or tells its team it stopped", "[projectile]") {
    Range flying;
    const ObjectId id = flying.fire(weapon_of(fused_shot()), launch_at(20, 1000));
    REQUIRE(id != NO_OBJECT);
    flying.block(id).phase = WalkPhase::FLYING;
    flying.frame(id);
    CHECK(flying.gone(id));
    // It lands (messages FLIGHT_ENDED and SHOT_STOPPED), then its team hears it is gone (STOPPED_SHOT_GONE).
    CHECK(flying.team(1).block.walking_shots == -1);
    CHECK(flying.team(1).transient.stopped_shots == 0);
    CHECK(flying.state.unported.parts.empty());

    // A stopped one's team hears message STOPPED_SHOT_GONE.
    Range stopped;
    const ObjectId other = stopped.fire(weapon_of(fused_shot()), launch_at(20, 1000));
    REQUIRE(other != NO_OBJECT);
    stopped.block(other).phase = WalkPhase::LANDED;
    stopped.frame(other);
    CHECK(stopped.gone(other));
    CHECK(stopped.team(1).transient.stopped_shots == -1);
    CHECK(stopped.team(2).transient.stopped_shots == 0);
    CHECK(stopped.state.unported.parts.empty());
}

TEST_CASE("a projectile of no team tells no team it is gone", "[projectile]") {
    Range range;
    LaunchParams launch = launch_at(20, 1000);
    launch.team = 0;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch);
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    CHECK(range.gone(id));
    CHECK(range.team(1).block.busy == 0);
    CHECK(range.team(2).block.busy == 0);
}

TEST_CASE("a projectile's frame turns its heading by its steer from logic version 29", "[projectile]") {
    for (const std::int32_t version : {29, 28}) {
        INFO("logic version " << version);
        Range range;
        const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.state.settings.logic_version = version;
        range.block(id).heading = 100;
        range.block(id).steer = STEER_STEP;
        range.frame(id);
        CHECK(range.block(id).heading == (version >= 29 ? 100 + STEER_STEP : 100));
        CHECK(range.block(id).steer == (version >= 29 ? 0 : STEER_STEP));
    }
}

TEST_CASE("a projectile's fuse burns 20 ms a frame down to 0, and then it explodes", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 30;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.state.data.frame.physics_countdown = 0;
    range.frame(id);
    CHECK(range.block(id).fuse_left_ms == 10);
    // Its first frame is over.
    CHECK(range.block(id).just_launched == 0);
    CHECK(range.state.data.frame.physics_countdown == 12);
    range.frame(id);
    CHECK(range.block(id).fuse_left_ms == 0);
    CHECK_FALSE(range.gone(id));
    range.frame(id);
    CHECK(range.gone(id));
    // Only the explosion's draw: a shot without ticks picks no sound.
    CHECK(range.state.data.random.match_random == after_match_draws(0, 1));
}

TEST_CASE("the last 800 ms of a fuse pick the ticking sound once, for the first shot of a cycle", "[projectile]") {
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 830;
    shot.cycle_length = 1;
    WeaponDef weapon = weapon_of(shot, shot);
    change_shots(weapon, [](ShotSet& shots) { shots.fuse_ticks = 1; });
    Range range;
    const ObjectId id = range.fire(weapon, launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    CHECK(range.block(id).fuse_left_ms == 810);
    CHECK(range.block(id).fuse_ticks == 1);
    CHECK(range.state.data.random.match_random == 0u);
    range.frame(id);
    CHECK(range.block(id).fuse_left_ms == 790);
    CHECK(range.block(id).fuse_ticks == 0);
    CHECK(range.state.data.random.match_random == after_match_draws(0, 1));
    range.frame(id);
    CHECK(range.state.data.random.match_random == after_match_draws(0, 1));

    // A later shot of a cycle ticks without one.
    Range cycle;
    LaunchParams launch = launch_at(20, 10);
    launch.cycle = 1;
    const ObjectId later = cycle.fire(weapon, launch);
    REQUIRE(later != NO_OBJECT);
    cycle.frame(later);
    cycle.frame(later);
    CHECK(cycle.block(later).fuse_left_ms == 790);
    CHECK(cycle.block(later).fuse_ticks == 1);
    CHECK(cycle.state.data.random.match_random == 0u);
}

TEST_CASE("after the fuse the camera's delay runs out before the shot explodes", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 0;
    shot.delay_ms = 30;
    LaunchParams launch = launch_at(20, 10);
    launch.fuse_ms = 0;
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    CHECK(range.block(id).delay_left == 10);
    CHECK(range.block(id).delay_sound_queued == 1);
    range.frame(id);
    CHECK(range.block(id).delay_left == 0);
    CHECK_FALSE(range.gone(id));
    range.frame(id);
    CHECK(range.gone(id));
}

TEST_CASE("a camera that waits for the shot to rest keeps its delay while the shot moves", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 0;
    shot.delay_ms = 30;
    shot.delay_waits_for_rest = 1;
    LaunchParams launch = launch_at(20, 10);
    launch.fuse_ms = 0;
    launch.speed_x = px(1);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    CHECK(range.block(id).delay_left == 30);
    CHECK(range.block(id).delay_sound_queued == 0);
    range.projectile(id).entity.block.speed_x = Fixed();
    range.frame(id);
    CHECK(range.block(id).delay_left == 10);
    CHECK(range.block(id).delay_sound_queued == 1);
}

TEST_CASE("a flying walking shot whose fuse is out lands instead of exploding", "[projectile]") {
    struct Case {
        WalkPhase phase;
        std::int32_t takes_off;
        bool explodes;
    };

    for (const Case& test :
         {Case{WalkPhase::FLYING, 1, false}, Case{WalkPhase::WALKING, 1, true}, Case{WalkPhase::FLYING, 0, true}}) {
        INFO("phase " << std::to_underlying(test.phase) << " takes off " << test.takes_off);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = Flight::WALKING;
        shot.fuse_ms = 0;
        shot.air_sprite = test.takes_off;
        LaunchParams launch = launch_at(20, 10);
        launch.fuse_ms = 0;
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        range.block(id).phase = test.phase;
        range.frame(id);
        CHECK(range.gone(id) == test.explodes);
        // Flying, it lands here, or when it is gone.
        CHECK(range.team(1).block.walking_shots == (test.phase == WalkPhase::FLYING ? -1 : 0));
    }
}

TEST_CASE("a projectile too far from the map's middle explodes", "[projectile]") {
    // 20 is 940 pixels from the middle of a map 1920 wide.
    for (const auto& [limit, gone] : {std::pair{940, true}, std::pair{941, false}}) {
        INFO("side limit " << limit);
        Range range;
        range.state.setup.side_limit = limit;
        const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.frame(id);
        CHECK(range.gone(id) == gone);
    }
}

TEST_CASE("a flying walking shot that drowns lands", "[projectile]") {
    for (const WalkPhase phase : {WalkPhase::FLYING, WalkPhase::WALKING}) {
        INFO("phase " << std::to_underlying(phase));
        Range range;
        const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.block(id).phase = phase;
        range.projectile(id).entity.block.drowned = 1;
        range.frame(id);
        CHECK_FALSE(range.gone(id));
        CHECK((range.block(id).phase == WalkPhase::LANDED) == (phase == WalkPhase::FLYING));
        // A flying shot sets the camera on itself.
        CHECK(range.state.transient.camera_focus.set.used == (phase == WalkPhase::FLYING ? 1 : 0));
    }
}

TEST_CASE("a bouncing shot at rest with bounces left explodes when its shot says so", "[projectile]") {
    struct Case {
        Flight flight;
        bool moving;
        std::int32_t bounces;
        std::uint32_t sides;
        bool explodes;
    };

    for (const Case& test :
         {Case{Flight::BALLISTIC, false, 1, 8, true}, Case{Flight::UNKNOWN_5, false, 1, 8, true},
          Case{Flight::HOMING, false, 1, 8, false}, Case{Flight::BALLISTIC, true, 1, 8, false},
          Case{Flight::BALLISTIC, false, 0, 8, false}, Case{Flight::BALLISTIC, false, 1, 4, false}}) {
        INFO("flight " << std::to_underlying(test.flight) << " moving " << test.moving << " bounces " << test.bounces
                       << " sides " << test.sides);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = test.flight;
        shot.bounces_left = test.bounces;
        shot.bounce_directions = test.sides;
        LaunchParams launch = launch_at(20, 10);

        if (test.moving) {
            launch.speed_x = px(1);
        }

        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        range.frame(id);
        CHECK(range.gone(id) == test.explodes);
    }
}

TEST_CASE("a burrowing shot in the air flies on until it goes in", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.flight = Flight::BURROWING;
    const ObjectId burrowing = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(burrowing != NO_OBJECT);
    range.frame(burrowing);
    CHECK_FALSE(range.gone(burrowing));
    CHECK(range.block(burrowing).dig_time == 0);
    // A bouncing shot's flight needs nothing more.
    Range bouncing;
    const ObjectId id = bouncing.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    bouncing.frame(id);
    CHECK(bouncing.state.unported.parts.empty());
}

TEST_CASE("a homing shot that drowns becomes a plain shot if it hits the water", "[projectile]") {
    for (const std::uint32_t hits : {WATER_LAYER, layer_bit(Layer::STANDING_WORMS)}) {
        INFO("hits " << hits);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = Flight::HOMING;
        shot.hits = hits;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.projectile(id).entity.block.drowned = 1;
        range.frame(id);
        const bool plain = hits == WATER_LAYER;
        CHECK(range.block(id).shot.flight == (plain ? Flight::NONE : Flight::HOMING));
        CHECK(range.state.unported.parts.empty());
    }
}

TEST_CASE("a detonator whose team has no worm in play goes off within three seconds", "[projectile]") {
    struct Case {
        std::int32_t team;
        std::uint32_t active_worm;
        Detonation detonation;
        std::int32_t fuse;
        std::int32_t fuse_after;  // after the frame's 20 ms
        bool lost;
    };

    for (const Case& test :
         {Case{1, 0, Detonation::EXPLODES, 5000, 3000, true}, Case{1, 0, Detonation::CUTS_FUSE, 1000, 980, true},
          Case{1, 1, Detonation::EXPLODES, 5000, 4980, false}, Case{0, 0, Detonation::EXPLODES, 5000, 4980, false},
          Case{1, 0, Detonation::NONE, 5000, 4980, false}}) {
        INFO("team " << test.team << " worm in play " << test.active_worm << " detonation "
                     << std::to_underlying(test.detonation));
        Range range;
        range.state.data.teams.teams[0].active_worm = test.active_worm;
        ShotConfig shot = fused_shot();
        shot.detonation = test.detonation;
        shot.fuse_shown_ms = 7;
        shot.fuse_ms = test.fuse;
        LaunchParams launch = launch_at(20, 10);
        launch.team = test.team;
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        range.frame(id);
        const ProjectileBlock& block = range.block(id);
        CHECK(block.fuse_left_ms == test.fuse_after);
        CHECK(block.shot.detonation == (test.lost ? Detonation::NONE : test.detonation));
        CHECK(block.shot.fuse_shown_ms == (test.lost ? 0 : 7));
    }
}

TEST_CASE("a projectile's trail puffs smoke above the water and bubbles below it", "[projectile]") {
    struct Case {
        std::int32_t y;
        std::uint32_t drowned;
        std::int32_t held;  // the entity's halve_impulse
        std::int32_t homing;
        int draws;
    };

    // Two puffs (two draws each) at 50 / 25 a frame, one homing at 25 / 25;
    // two bubbles (a draw each) at 400 / 200, one homing at 200 / 200. The
    // water is at 900.
    for (const Case& test : {Case{10, 0, 0, 0, 4}, Case{10, 0, 0, 1, 2}, Case{950, 0, 0, 0, 2}, Case{950, 0, 0, 1, 1},
                             Case{10, 1, 0, 0, 2}, Case{10, 0, 1, 0, 2}}) {
        INFO("y " << test.y << " drowned " << test.drowned << " held " << test.held << " homing " << test.homing);
        Range range;
        ShotConfig shot = fused_shot();
        shot.trail_rate = 50;
        shot.bubble_rate = 400;
        shot.bounce_directions = 25;
        shot.unknown_2 = 200;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, test.y));
        REQUIRE(id != NO_OBJECT);
        EntityBlock& entity = range.projectile(id).entity.block;
        entity.drowned = test.drowned;
        entity.halve_impulse = test.held;
        range.block(id).homing_started = test.homing;
        range.frame(id);
        CHECK(range.state.data.random.secondary_random == after_secondary_draws(test.draws));
        CHECK(range.block(id).trail_progress == 0);
        // Each puff or bubble told, with the generator before its draws.
        const auto told = range.events.told<TrailLeft>();
        const bool bubbles = test.y > 900 || test.drowned != 0 || test.held != 0;
        REQUIRE(told.size() == static_cast<std::size_t>(bubbles ? test.draws : test.draws / 2));
        CHECK(told[0].bubble == bubbles);
        CHECK(told[0].secondary_random == 0u);
        CHECK(told.back().secondary_random == after_secondary_draws(bubbles ? test.draws - 1 : test.draws - 2));
        // The splash counts as shown while its impulses are halved.
        CHECK(range.block(id).in_water_announced == test.held);
    }
}

TEST_CASE("a projectile's trail carries its progress between frames", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.trail_rate = 10;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    // 10 / 25 of a puff a frame: 26214.
    range.frame(id);
    range.frame(id);
    CHECK(range.block(id).trail_progress == 2 * 26214);
    CHECK(range.state.data.random.secondary_random == 0u);
    range.frame(id);
    CHECK(range.block(id).trail_progress == 3 * 26214 - 0x10000);
    CHECK(range.state.data.random.secondary_random == after_secondary_draws(2));
}

TEST_CASE("a sparkling shot throws a spark each time its sparkle passes 1.0, and the sparkle fades", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.extra_layers = SPARKLES;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    ProjectileBlock& block = range.block(id);
    block.sparkle_rate = 0x18000;
    range.frame(id);
    // One spark, four draws; the rate is held to 1.0.
    REQUIRE(range.events.told<SparkThrown>().size() == 1);
    CHECK(range.events.told<SparkThrown>()[0].secondary_random == 0u);
    CHECK(block.sparkle_progress == 0x8000);
    CHECK(block.sparkle_rate == 0x10000);
    CHECK(range.state.data.random.secondary_random == after_secondary_draws(4));
    range.frame(id);
    CHECK(block.sparkle_progress == 0x8000);
    CHECK(block.sparkle_rate == 0x10000 - 3276);
    CHECK(range.state.data.random.secondary_random == after_secondary_draws(8));
    // A slow sparkle throws nothing and fades to nothing.
    block.sparkle_rate = 1000;
    range.frame(id);
    CHECK(block.sparkle_progress == 0x8000 + 1000);
    CHECK(block.sparkle_rate == 0);
    CHECK(range.state.data.random.secondary_random == after_secondary_draws(8));
}

TEST_CASE("a shot that does not sparkle keeps its sparkle as it is", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.block(id).sparkle_rate = 0x18000;
    range.frame(id);
    CHECK(range.block(id).sparkle_rate == 0x18000);
    CHECK(range.block(id).sparkle_progress == 0);
    CHECK(range.state.data.random.secondary_random == 0u);
}

TEST_CASE("a moving projectile is pushed at random each frame by its wobble", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.wobble_percent = 50;
    LaunchParams launch = launch_at(20, 10);
    launch.speed_x = px(1);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    // Two draws whose bits 8..23 less 0x8000 are -4365 and -12247, halved.
    const EntityBlock& entity = range.projectile(id).entity.block;
    CHECK(entity.speed_x == Fixed::from_raw(0x10000 - 2182));
    CHECK(entity.speed_y == Fixed::from_raw(-6123));
    CHECK(range.state.data.random.match_random == after_match_draws(0, 2));
}

TEST_CASE("a projectile at rest, afloat or holding its impulses back does not wobble", "[projectile]") {
    struct Case {
        std::int32_t speed;
        std::uint32_t drowned;
        std::int32_t held;
    };

    for (const Case& test : {Case{0, 0, 0}, Case{1, 1, 0}, Case{1, 0, 1}}) {
        INFO("speed " << test.speed << " drowned " << test.drowned << " held " << test.held);
        Range range;
        ShotConfig shot = fused_shot();
        shot.wobble_percent = 50;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(test.speed);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        range.projectile(id).entity.block.drowned = test.drowned;
        range.projectile(id).entity.block.halve_impulse = test.held;
        range.frame(id);
        CHECK(range.projectile(id).entity.block.speed_x == px(test.speed));
        CHECK(range.state.data.random.match_random == 0u);
    }
}

TEST_CASE("a projectile that drowns loses its detonator and collides with the water only, once", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.detonation = Detonation::EXPLODES;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    EntityBlock& entity = range.projectile(id).entity.block;
    entity.drowned = 1;
    range.frame(id);
    // The camera looks at it sunk.
    CHECK(range.state.transient.camera_focus.by_reason[10].used == 1);
    CHECK(range.block(id).shot.detonation == Detonation::NONE);
    CHECK(entity.collides_with == WATER_LAYER);
    CHECK(range.block(id).drowned_handled == 1);
    // Under water the fuse stops burning.
    CHECK(range.block(id).fuse_left_ms == 3000);
    entity.collides_with = 0;
    range.frame(id);
    CHECK(entity.collides_with == 0u);
}

TEST_CASE("an explosion pushes a projectile the wind moves, or every one by the scheme", "[projectile]") {
    struct Case {
        std::int32_t wind;
        bool push_all;
        bool pushed;
    };

    for (const Case& test : {Case{100, false, true}, Case{0, true, true}, Case{0, false, false}}) {
        INFO("wind " << test.wind << " every projectile " << test.push_all);
        Range range;
        range.state.settings.explosions_push_projectiles = test.push_all;
        ShotConfig shot = fused_shot();
        shot.wind_percent = test.wind;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.send(id, MessageId::EXPLOSION, blast_below(0, 30));
        // Ten pixels away with a strength of 30: a hit of 25 and a push of
        // five pixels up.
        const EntityBlock& entity = range.projectile(id).entity.block;
        CHECK(entity.speed_y == (test.pushed ? px(-5) : Fixed()));
        CHECK(entity.speed_x == Fixed());
        CHECK(entity.impulse_total == (test.pushed ? 25 : 0));
    }
}

TEST_CASE("from logic version 78 a projectile does not report an explosion's push", "[projectile]") {
    // A report of an explosion with no strength would be a division by zero.
    for (const std::int32_t version : {78, 77}) {
        INFO("logic version " << version);
        Range range;
        ShotConfig shot = fused_shot();
        shot.wind_percent = 100;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.state.settings.logic_version = version;
        range.send(id, MessageId::EXPLOSION, blast_below(1, 0));
        CHECK(range.noted("a division WA.exe faults on (an explosion's hit report)") == (version < 78));
    }
}

TEST_CASE("before logic version 78 the scheme's switch decides whether explosions push projectiles", "[projectile]") {
    struct Case {
        bool push_all;
        std::int32_t wind;
        bool pushed;
        bool reported;
    };

    for (const Case& test : {Case{false, 100, true, true}, Case{false, 0, false, false}, Case{true, 0, true, false},
                             Case{true, 100, true, false}}) {
        INFO("every projectile " << test.push_all << " wind " << test.wind);
        Range range;
        range.state.settings.explosions_push_projectiles = test.push_all;
        ShotConfig shot = fused_shot();
        shot.wind_percent = test.wind;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.state.settings.logic_version = 77;
        range.manager().turn.last_team = 1;
        range.send(id, MessageId::EXPLOSION, blast_below(1, 30));
        CHECK(range.projectile(id).entity.block.speed_y == (test.pushed ? px(-5) : Fixed()));
        // A report reaches the manager, which marks the turn's team in the
        // band of the hit: 25 of 30 is 83 percent.
        CHECK(range.manager().turn.status_teams[1] == (test.reported ? 1u : 0u));
    }
}

TEST_CASE("its team's fire key sets a projectile's detonator off", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.detonation = Detonation::EXPLODES;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.send(id, FIRE_KEY, payload_of({2}));
    CHECK(range.projectile(id).entity.block.state == 0);
    range.send(id, FIRE_KEY, payload_of({1}));
    CHECK(range.projectile(id).entity.block.state == 1);
    CHECK(range.state.unported.parts.empty());
    // It explodes at its next frame.
    range.frame(id);
    CHECK(range.gone(id));
}

TEST_CASE("a drowned projectile's detonator does not answer the fire key", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.detonation = Detonation::EXPLODES;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.projectile(id).entity.block.drowned = 1;
    range.send(id, FIRE_KEY, payload_of({1}));
    CHECK(range.projectile(id).entity.block.state == 0);
}

TEST_CASE("a detonated cluster shot's fragments wait or go early, by its kind", "[projectile]") {
    struct Case {
        std::int32_t fragments;
        std::int32_t version;
        std::int32_t sprite;
        std::int32_t state;
        bool early;
    };

    for (const Case& test : {Case{3, 400, 0, 2, false}, Case{1, 495, 65, 1, true}, Case{1, 496, 65, 1, false},
                             Case{1, 495, 64, 1, false}, Case{0, 495, 65, 1, false}}) {
        INFO("fragments " << test.fragments << " logic version " << test.version << " sprite " << test.sprite);
        Range range;
        ShotConfig shot = fused_shot();
        shot.detonation = Detonation::EXPLODES;
        shot.sprite = test.sprite;
        const ObjectId id = range.fire(weapon_of(shot, {}, test.fragments), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.state.settings.logic_version = test.version;
        range.send(id, FIRE_KEY, payload_of({1}));
        CHECK(range.projectile(id).entity.block.state == test.state);
        CHECK((range.projectile(id).detonated_early != 0) == test.early);
    }
}

TEST_CASE("a launched sheep set off early owes its team a Detonate once its fragments are out", "[projectile]") {
    for (const std::int32_t team : {1, 0}) {
        INFO("team " << team);
        Range range;
        ShotConfig shot = fused_shot();
        shot.detonation = Detonation::EXPLODES;
        shot.sprite = std::to_underlying(wh::ids::Sprite::SHEEPLAU);
        const ObjectId id = range.fire(weapon_of(shot, fused_shot(), 1), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.state.settings.logic_version = 495;
        range.send(id, FIRE_KEY, payload_of({1}));
        REQUIRE(range.projectile(id).detonated_early == 1);
        // A shot with no team owes nothing.
        range.block(id).launch.team = team;
        range.team(1).block.has_turn = 1;
        range.frame(id);
        CHECK(range.gone(id));
        CHECK(range.projectile(id).detonated_early == 0);
        // The manager passes it to the teams; team 1, with the turn, queues it.
        CHECK(range.events.told<DetonateQueued>().size() == (team == 1 ? 1U : 0U));
        CHECK(range.state.unported.parts.empty());
    }
}

TEST_CASE("the fire key cuts a timed detonator's fuse to under half a second", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.detonation = Detonation::CUTS_FUSE;
    shot.fuse_shown_ms = 7;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.send(id, FIRE_KEY, payload_of({1}));
    // The draw's low word, 0xF35F, modulo 500.
    CHECK(range.block(id).fuse_left_ms == 303);
    CHECK(range.block(id).shot.detonation == Detonation::NONE);
    CHECK(range.block(id).shot.fuse_shown_ms == 0);
    CHECK(range.state.data.random.match_random == after_match_draws(0, 1));
    CHECK(range.projectile(id).entity.block.state == 0);
}

TEST_CASE("a shot without a detonator ignores the fire key", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.send(id, FIRE_KEY, payload_of({1}));
    CHECK(range.projectile(id).entity.block.state == 0);
    CHECK(range.block(id).fuse_left_ms == 3000);
    CHECK(range.state.data.random.match_random == 0u);
}

TEST_CASE("the fire key takes a walking shot that can fly into the air and lands it, before its detonator",
          "[projectile]") {
    struct Case {
        WalkPhase phase;
        std::int32_t y;  // the water is at 900
        std::int32_t takes_off;
        WalkPhase after;  // the detonator went off when it did not change
    };

    for (const Case& test :
         {Case{WalkPhase::WALKING, 10, 1, WalkPhase::FLYING}, Case{WalkPhase::FLYING, 10, 1, WalkPhase::LANDED},
          Case{WalkPhase::FLYING, 950, 1, WalkPhase::FLYING}, Case{WalkPhase::LANDED, 10, 1, WalkPhase::LANDED},
          Case{WalkPhase::WALKING, 10, 0, WalkPhase::WALKING}}) {
        INFO("phase " << std::to_underlying(test.phase) << " y " << test.y << " takes off " << test.takes_off);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = Flight::WALKING;
        shot.detonation = Detonation::EXPLODES;
        shot.air_sprite = test.takes_off;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, test.y));
        REQUIRE(id != NO_OBJECT);
        range.block(id).phase = test.phase;
        range.send(id, FIRE_KEY, payload_of({1}));
        CHECK(range.block(id).phase == test.after);
        CHECK(range.projectile(id).entity.block.state == (test.phase == test.after ? 1 : 0));
        CHECK(range.state.unported.parts.empty());
    }
}

TEST_CASE("its team's turn keys steer a walking shot, a step at most either way", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    ProjectileBlock& block = range.block(id);
    block.phase = WalkPhase::FLYING;

    for (const auto& [key, steer] :
         {std::pair{TURN_RIGHT_KEY, STEER_STEP}, std::pair{TURN_RIGHT_KEY, STEER_STEP}, std::pair{TURN_LEFT_KEY, 0},
          std::pair{TURN_LEFT_KEY, -STEER_STEP}, std::pair{TURN_LEFT_KEY, -STEER_STEP}}) {
        range.send(id, key, payload_of({1}));
        CHECK(block.steer == steer);
    }

    CHECK(block.heading == 0);
    // Another team's keys, or a shot that is not walking, change nothing.
    range.send(id, TURN_RIGHT_KEY, payload_of({2}));
    CHECK(block.steer == -STEER_STEP);
    block.phase = WalkPhase::LANDED;
    range.send(id, TURN_RIGHT_KEY, payload_of({1}));
    CHECK(block.steer == -STEER_STEP);
}

TEST_CASE("before logic version 29 the turn keys turn a walking shot's heading at once", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.state.settings.logic_version = 28;
    ProjectileBlock& block = range.block(id);
    block.phase = WalkPhase::FLYING;
    range.send(id, TURN_LEFT_KEY, payload_of({1}));
    CHECK(block.heading == -STEER_STEP);
    range.send(id, TURN_RIGHT_KEY, payload_of({1}));
    range.send(id, TURN_RIGHT_KEY, payload_of({1}));
    CHECK(block.heading == STEER_STEP);
    CHECK(block.steer == 0);
}

TEST_CASE("message TURN_TIME_EXTENDED scales a walking shot's fuse, or makes it endless", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.flight = Flight::WALKING;
    shot.fuse_ms = 1000;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    const ProjectileBlock& block = range.block(id);
    // Words 1 and 2 add half the fuse.
    range.send(id, FUSE_MESSAGE, payload_of({1, 1, 2}));
    CHECK(block.fuse_left_ms == 1500);
    range.send(id, FUSE_MESSAGE, payload_of({2, 1, 2}));
    CHECK(block.fuse_left_ms == 1500);
    range.send(id, FUSE_MESSAGE, payload_of({1, 1, 0}));
    CHECK(range.noted("a division WA.exe faults on (message TURN_TIME_EXTENDED)"));
    CHECK(block.fuse_left_ms == 1500);
    range.send(id, FUSE_MESSAGE, payload_of({1, -1, 0}));
    CHECK(block.fuse_left_ms == 0x7FFFFFFF);

    // Another delivery keeps its fuse.
    Range bouncing;
    const ObjectId other = bouncing.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(other != NO_OBJECT);
    bouncing.send(other, FUSE_MESSAGE, payload_of({1, 1, 2}));
    CHECK(bouncing.block(other).fuse_left_ms == 3000);
}

TEST_CASE("the messages a projectile does not handle leave it as it is", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    const auto block = bytes_of(range.block(id));
    const auto entity = bytes_of(range.projectile(id).entity.block);

    // The step's start, drawing, the presentation and the sounds.
    for (const MessageId message_id :
         {MessageId::PRE_PHYSICS, MessageId::RENDER, MessageId::PRESENTATION, MessageId::REPLAY_OVER}) {
        range.send(id, message_id, payload_of({1}));
    }

    CHECK(bytes_of(range.block(id)) == block);
    CHECK(bytes_of(range.projectile(id).entity.block) == entity);
    CHECK(range.state.data.random.match_random == 0u);
    CHECK(range.state.data.random.secondary_random == 0u);
}

TEST_CASE("a projectile explodes on what its shot hits, keeping the speed it hit with", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.hits = layer_bit(Layer::GRAVESTONES);
    LaunchParams launch = launch_at(20, 10);
    launch.speed_x = px(2);
    launch.speed_y = px(-4);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    const ObjectId stone = range.add_stone(21, 10);
    CHECK(range.hit(id, stone, HitSide::RIGHT));
    const EntityBlock& entity = range.projectile(id).entity.block;
    CHECK(entity.state == 1);
    CHECK(entity.targetable == 0u);
    CHECK(range.block(id).hit_speed_x == px(2));
    CHECK(range.block(id).hit_speed_y == px(-4));
    CHECK(entity.speed_x == px(2));
    CHECK(entity.speed_y == px(-4));
    // Half of the speed it hit with goes into its sparkle.
    CHECK(range.block(id).sparkle_rate == 0x30000);
    CHECK(range.state.data.random.match_random == 0u);
    // The stone took nothing.
    CHECK(range.entity(stone).speed_x == Fixed());
}

TEST_CASE("a walking shot that has stopped explodes on anything", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.block(id).phase = WalkPhase::LANDED;
    CHECK(range.hit(id, range.landscape, HitSide::DOWN));
    CHECK(range.projectile(id).entity.block.state == 1);
}

TEST_CASE("a projectile bounces off what is not an entity as off a wall", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.hits = 0xFFFFFFFF;
    LaunchParams launch = launch_at(20, 10);
    launch.speed_x = px(2);
    launch.speed_y = px(-4);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.hit(id, range.teams[0], HitSide::RIGHT));
    const EntityBlock& entity = range.projectile(id).entity.block;
    CHECK(entity.state == 0);
    // Its run turned back at 0.6, half its fall kept.
    CHECK(entity.speed_x == Fixed::from_raw(-0x13332));
    CHECK(entity.speed_y == px(-2));
}

TEST_CASE("a flying shot explodes on what it hits or lands, which is not ported", "[projectile]") {
    struct Case {
        std::uint32_t hits;
        std::int32_t landing;  // its flight's words 0x3AC and 0x3B0
        std::int32_t ending;
        bool explodes;
        bool lands;
    };

    for (const Case& test : {Case{layer_bit(Layer::GRAVESTONES), 0, 0, true, false}, Case{0, 0, 1, true, false},
                             Case{0, 0, 0, false, true}, Case{0, 1, 0, false, false}}) {
        INFO("hits " << test.hits << " landing " << test.landing << " ending " << test.ending);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = Flight::BURROWING;
        shot.hits = test.hits;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(2);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        range.block(id).dig_frames = test.landing;
        range.block(id).surfaced = test.ending;
        const ObjectId stone = range.add_stone(21, 10);
        CHECK(range.hit(id, stone, HitSide::RIGHT));
        CHECK(range.projectile(id).entity.block.state == (test.explodes ? 1 : 0));
        // Going in, it keeps where and how fast it went in, and digs.
        const ProjectileBlock& block = range.block(id);
        CHECK((block.dig_frames == 10) == test.lands);

        if (test.lands) {
            CHECK(block.dig_x == px(20));
            CHECK(block.dig_y == px(10));
            CHECK(block.dig_speed_x == px(2));
            CHECK(block.dig_time == 0);
            CHECK(range.projectile(id).entity.block.settle_hold == 1);
        }

        // Flying on, it trades momentum with the stone as any entity would.
        CHECK(range.entity(stone).speed_x == (test.explodes || test.lands ? Fixed() : px(1)));
    }
}

TEST_CASE("a walking shot with ground right below it stops where it hits", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.flight = Flight::WALKING;
    shot.extra_layers = layer_bit(Layer::LANDSCAPE);
    LaunchParams launch = launch_at(20, 10);
    launch.speed_x = px(2);
    launch.speed_y = px(3);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    range.solid(20, 11, 21, 12);
    CHECK(range.hit(id, range.landscape, HitSide::RIGHT));
    const EntityBlock& entity = range.projectile(id).entity.block;
    CHECK(entity.speed_x == Fixed());
    CHECK(entity.speed_y == Fixed());
    CHECK(entity.state == 0);
    CHECK(range.state.data.random.match_random == 0u);
}

TEST_CASE("a walking shot now and then turns to face its run when it hits a wall", "[projectile]") {
    struct Case {
        std::uint32_t seed;  // 1972's next draw, 0x00150F83, has its top four bits clear
        HitSide side;
        std::int32_t run;
        std::int32_t facing;  // before the hit
        std::int32_t faces;
    };

    for (const Case& test : {Case{1972, HitSide::LEFT, -2, 1, -1}, Case{1972, HitSide::RIGHT, 2, -1, 1},
                             Case{1972, HitSide::DOWN, -2, 1, 1}, Case{0, HitSide::LEFT, -2, 1, 1}}) {
        INFO("seed " << test.seed << " side " << std::to_underlying(test.side) << " run " << test.run);
        Range range;
        range.state.data.random.match_random = test.seed;
        ShotConfig shot = fused_shot();
        shot.flight = Flight::WALKING;
        shot.extra_layers = layer_bit(Layer::LANDSCAPE);
        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(test.run);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        range.block(id).direction = test.facing;
        CHECK(range.hit(id, range.landscape, test.side));
        CHECK(range.block(id).direction == test.faces);
        CHECK(range.state.data.random.match_random == after_match_draws(test.seed, 1));
    }
}

TEST_CASE("a bouncing shot bounces off the sides its shot names and may turn back", "[projectile]") {
    struct Case {
        Flight flight;
        std::int32_t run;
        std::int32_t reflect;
        std::int32_t after;  // its run after the floor took half
    };

    // The draw's low ten bits are 0x35F, 63 modulo 100: a chance above 63
    // percent turns it back, its fall added to its run.
    for (const Case& test :
         {Case{Flight::BALLISTIC, 2, 63, 1}, Case{Flight::BALLISTIC, 2, 64, -3}, Case{Flight::UNKNOWN_5, -2, 64, 3}}) {
        INFO("flight " << std::to_underlying(test.flight) << " run " << test.run << " reflect " << test.reflect);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = test.flight;
        shot.bounce_directions = 1u << 3;
        shot.reflect_percent = test.reflect;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(test.run);
        launch.speed_y = px(4);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.hit(id, range.landscape, HitSide::DOWN));
        const EntityBlock& entity = range.projectile(id).entity.block;
        CHECK(entity.speed_x == px(test.after));
        // The floor turns the fall back at half.
        CHECK(entity.speed_y == px(-2));
        CHECK(range.state.data.random.match_random == after_match_draws(0, 1));
    }

    // A side it does not bounce off draws nothing.
    Range range;
    ShotConfig shot = fused_shot();
    shot.bounce_directions = 1u << 3;
    shot.reflect_percent = 100;
    LaunchParams launch = launch_at(20, 10);
    launch.speed_x = px(2);
    launch.speed_y = px(4);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.hit(id, range.landscape, HitSide::RIGHT));
    CHECK(range.projectile(id).entity.block.speed_x == Fixed::from_raw(-0x13332));
    CHECK(range.state.data.random.match_random == 0u);
}

TEST_CASE("a bouncing shot counts its bounces down and explodes at the last", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.bounce_directions = 1u << 3;
    shot.bounces_left = 2;
    LaunchParams launch = launch_at(20, 10);
    launch.speed_y = px(4);
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    const EntityBlock& entity = range.projectile(id).entity.block;
    CHECK(range.hit(id, range.landscape, HitSide::DOWN));
    CHECK(range.block(id).shot.bounces_left == 1);
    CHECK(entity.state == 0);
    CHECK(entity.speed_y == px(-2));
    CHECK(range.hit(id, range.landscape, HitSide::DOWN));
    CHECK(range.block(id).shot.bounces_left == 0);
    CHECK(entity.state == 1);
    CHECK(entity.targetable == 0u);
    // The last bounce neither draws nor bounces.
    CHECK(entity.speed_y == px(-2));
    CHECK(range.state.data.random.match_random == after_match_draws(0, 1));
}

TEST_CASE("a bouncing shot of sprite 64 throws twelve fires around it before its explosion", "[projectile]") {
    for (const std::int32_t version : {500, 391}) {
        INFO("logic version " << version);
        Range range;
        range.state.settings.logic_version = version;
        range.state.settings.max_fires = 40;
        EventListener fires{};
        fires.keys = {.first = 0, .second = 23};
        const ObjectId pit = range.state.objects.add(range.root, fires);
        ShotConfig shot = fused_shot();
        shot.sprite = 64;
        shot.bounce_directions = 1u << 3;
        shot.bounce_explosion_size = 20;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_y = px(4);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.hit(id, range.landscape, HitSide::DOWN));
        CHECK(range.state.objects.at(pit).children.slots().size() == 12);
        // The chance to turn back, two draws a fire and two in it, then the size.
        CHECK(range.state.data.random.match_random == after_match_draws(0, 50));
        CHECK(range.state.unported.parts.empty());
    }
}

TEST_CASE("a bounce makes an explosion of the shot's bounce size where the shot is", "[projectile]") {
    for (const std::int32_t sprite : {0}) {
        INFO("sprite " << sprite);
        Range range;
        range.pass_explosions();
        // A projectile the wind moves, at the bounce, takes the whole strength.
        ShotConfig watching = fused_shot();
        watching.wind_percent = 100;
        const ObjectId watcher = range.fire(weapon_of(watching), launch_at(20, 10));
        REQUIRE(watcher != NO_OBJECT);
        ShotConfig shot = fused_shot();
        shot.sprite = sprite;
        shot.bounce_directions = 1u << 3;
        shot.bounce_explosion_size = 20;
        shot.bounce_explosion_variance = 10;
        shot.bounce_explosion_push = 50;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_y = px(4);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.hit(id, range.landscape, HitSide::DOWN));
        CHECK(range.manager().turn.active_worm_x == px(20));
        CHECK(range.manager().turn.active_worm_y == px(10));
        // The chance to turn back, then the size: the second draw's low byte,
        // 0x32, takes 50 / 255 of the 4 between the variance's ends, 18 and 22.
        CHECK(range.state.data.random.match_random == after_match_draws(0, 2));
        CHECK(range.projectile(watcher).entity.block.impulse_total == 18);
        CHECK_FALSE(range.gone(id));
    }

    // Off a side it does not bounce off, there is none.
    Range range;
    ShotConfig shot = fused_shot();
    shot.bounce_directions = 1u << 3;
    shot.bounce_explosion_size = 20;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.hit(id, range.landscape, HitSide::RIGHT));
    CHECK(range.manager().turn.active_worm_y == Fixed());
}

TEST_CASE("a teamless shot's bounce explosion carries no team", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.bounce_directions = 1u << 3;
    shot.bounce_explosion_size = 20;
    LaunchParams launch = launch_at(20, 10);
    launch.team = 0;
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.hit(id, range.landscape, HitSide::DOWN));
    CHECK_FALSE(range.gone(id));
}

TEST_CASE("a projectile that starts or stops floating lets the camera follow it again", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.block(id).skip_splash_camera = 1;
    range.with_delivery([&](MatchDelivery& delivery) { floating_changed(delivery, id); });
    CHECK(range.block(id).skip_splash_camera == 0);
}

TEST_CASE("a projectile belongs to the team that fired it", "[projectile]") {
    Range range;
    LaunchParams launch = launch_at(20, 10);
    launch.team = 2;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(owner_team(range.state, id) == 2);
}

namespace {

// A cluster weapon: its first shot fused, its second `second`, and its
// fragments {1, -, count, speed %, spread %, degrees, turn}. The second
// shot's cycle is one sprite long.
WeaponDef cluster_of(ShotConfig second, const std::array<std::int32_t, 7>& fragments) {
    second.cycle_length = 1;
    WeaponDef weapon = weapon_of(fused_shot(), second);
    change_shots(weapon, [&](ShotSet& shots) { shots.fragments = fragments; });
    return weapon;
}

// A range with entity handles 9 to 12 free, so that fragments have handles.
class Battery : public Range {
public:
    Battery() {
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slots[1] = 10;
        state.data.handles.free_slots[2] = 11;
        state.data.handles.free_slots[3] = 12;
        state.data.handles.free_slot_count = 4;
    }

    // The shot fired at pixel (100, 50) in open air, exploding at its next
    // frame with entity state `state_value`; the fragments it scattered.
    std::vector<ObjectId> burst(const WeaponDef& weapon, std::int32_t state_value,
                                const std::function<void(Projectile&)>& prepare = {}) {
        shot = fire(weapon, launch_at(100, 50));
        REQUIRE(shot != NO_OBJECT);
        Projectile& parent = projectile(shot);
        parent.entity.block.state = state_value;

        if (prepare) {
            prepare(parent);
        }

        const std::size_t before = state.objects.size();
        frame(shot);
        std::vector<ObjectId> made;

        for (auto node = std::next(state.objects.begin(), static_cast<std::ptrdiff_t>(before));
             node != state.objects.end(); ++node) {
            made.push_back(node->id);
        }

        return made;
    }

    ObjectId shot = NO_OBJECT;
};

// The direction a fragment flies: degrees turned by a draw's share of `turn`.
wh::math::Angle fragment_direction(std::int32_t degrees, std::uint32_t draw, std::int32_t turn) {
    const std::int32_t units = Fixed::from_int(degrees).raw() / 360;
    const std::int32_t turned = turn * (static_cast<std::int32_t>(draw & 0xFFFF) - 0x8000) / 360;
    return wh::math::Angle{static_cast<std::uint16_t>(units + turned)};
}

std::int32_t scaled(std::int32_t speed, Fixed part) {
    return static_cast<std::int32_t>((std::int64_t{speed} * part.raw()) >> 16);
}

}  // namespace

TEST_CASE("an exploding cluster shot scatters its fragments, each turned and slowed by two draws", "[projectile]") {
    Battery battery;
    const std::vector<ObjectId> made = battery.burst(cluster_of(fused_shot(), {1, 0, 3, 100, 50, 90, 30}), 1);
    REQUIRE(made.size() == 3);
    const Projectile& parent = battery.projectile(battery.shot);
    CHECK(battery.gone(battery.shot));
    CHECK(parent.block.launch.cycle == 3);
    CHECK(battery.state.transient.weapon_load == 21);
    // One draw for the explosion's size, then two a fragment.
    wh::math::MatchRandom random(0);
    random.next(0);

    for (std::size_t index = 0; index < made.size(); ++index) {
        INFO("fragment " << index);
        const std::uint32_t first = random.next(0);
        const std::uint32_t second = random.next(0);
        const std::int32_t speed = 0x10000 + static_cast<std::int32_t>(((first & 0xFFFF) * 0x8000) >> 16) - 0x8000;
        const wh::math::Angle direction = fragment_direction(90, second, 30);
        const Fixed sine = wh::math::sine(direction);
        const Fixed cosine = wh::math::cosine(direction);
        const Projectile& fragment = battery.projectile(made[index]);
        CHECK(fragment.block.launch.cycle == static_cast<std::int32_t>(index) + 1);
        CHECK(fragment.block.fragments == parent.block.fragments);
        CHECK(fragment.block.launch.speed_x.raw() == 24 * scaled(speed, sine));
        CHECK(fragment.block.launch.speed_y.raw() == -24 * scaled(speed, cosine));
        CHECK(fragment.block.launch.x.raw() == parent.entity.block.x.raw() + 8 * sine.raw());
        CHECK(fragment.block.launch.y.raw() == parent.entity.block.y.raw() - 20 * cosine.raw());
        CHECK(fragment.entity.block.state == 0);
        CHECK_FALSE(battery.gone(made[index]));
    }

    CHECK(battery.state.data.random.match_random == random.state());
    // A fragment's own explosion scatters nothing: it is numbered in its cycle.
    CHECK(battery.state.unported.parts.empty());
}

TEST_CASE("the fragments of a shot that waited to explode explode at their first frame", "[projectile]") {
    Battery battery;
    const std::vector<ObjectId> made = battery.burst(cluster_of(fused_shot(), {3, 0, 2, 100, 0, 0, 0}), 2);
    REQUIRE(made.size() == 2);

    for (const ObjectId id : made) {
        CHECK(battery.projectile(id).entity.block.state == 1);
    }
}

TEST_CASE("without a direction of their own the fragments fly away from what the shot hit", "[projectile]") {
    struct Case {
        std::int32_t across;
        std::int32_t down;
        std::int32_t degrees;
    };

    for (const Case& test : {Case{5, 1, 270}, Case{-5, 1, 90}, Case{3, -3, 270}, Case{1, 5, 0}, Case{1, -5, 180}}) {
        INFO("hit speed " << test.across << ", " << test.down);
        Battery battery;
        const std::vector<ObjectId> made =
            battery.burst(cluster_of(fused_shot(), {1, 0, 1, 100, 0, -1, 0}), 1, [&](Projectile& parent) {
                parent.block.hit_speed_x = Fixed::from_raw(test.across);
                parent.block.hit_speed_y = Fixed::from_raw(test.down);
            });
        REQUIRE(made.size() == 1);
        const wh::math::Angle direction = fragment_direction(test.degrees, 0x8000, 0);
        const LaunchParams& launch = battery.projectile(made[0]).block.launch;
        CHECK(launch.speed_x.raw() == 24 * scaled(0x10000, wh::math::sine(direction)));
        CHECK(launch.speed_y.raw() == -24 * scaled(0x10000, wh::math::cosine(direction)));
    }
}

TEST_CASE("walking and burrowing fragments leave from where the shot was, at its speed", "[projectile]") {
    struct Case {
        Flight flight;
        std::int32_t speed_x;
        std::int32_t direction;
        std::int32_t launched_x;
    };

    for (const Case& test : {Case{Flight::WALKING, 0x3000, 1, 0x3000}, Case{Flight::WALKING, 0, 1, 0},
                             Case{Flight::BURROWING, 0, -1, -1}}) {
        INFO("speed " << test.speed_x << " direction " << test.direction);
        ShotConfig second = fused_shot();
        second.flight = test.flight;
        Battery battery;
        const std::vector<ObjectId> made =
            battery.burst(cluster_of(second, {1, 0, 1, 100, 0, 0, 0}), 1, [&](Projectile& parent) {
                parent.entity.block.speed_x = Fixed::from_raw(test.speed_x);
                parent.block.direction = test.direction;
            });
        REQUIRE(made.size() == 1);
        const Projectile& parent = battery.projectile(battery.shot);
        const LaunchParams& launch = battery.projectile(made[0]).block.launch;
        CHECK(launch.speed_x.raw() == test.launched_x);
        CHECK(launch.speed_y == parent.entity.block.speed_y);
        CHECK(launch.x == parent.entity.block.x);
        // A burrowing fragment, a later shot, jumps out from 8 pixels higher.
        CHECK(launch.y == parent.entity.block.y - Fixed::from_int(test.flight == Flight::BURROWING ? 8 : 0));
    }
}

TEST_CASE("fragments stop once the weapons in flight would weigh too much", "[projectile]") {
    for (const std::int32_t version : {59, 60}) {
        INFO("logic version " << version);
        Battery battery;
        battery.state.settings.logic_version = version;
        const std::vector<ObjectId> made =
            battery.burst(cluster_of(fused_shot(), {1, 0, 3, 100, 0, 0, 0}), 1,
                          [&](Projectile&) { battery.state.transient.weapon_load = 686; });
        CHECK(made.size() == 2);
        // Two fragments made, and the shot itself gone: 686 + 14 - 7.
        CHECK(battery.state.transient.weapon_load == 693);
        CHECK(battery.projectile(battery.shot).block.launch.cycle == 2);
        // Before logic version 60 the match also shows a message.
        CHECK(battery.state.data.random.game_state == (version < 60 ? GameState::FAULT : GameState::PLAYING));
    }
}

TEST_CASE("fragments without the object they go under are not ported", "[projectile]") {
    Battery battery;
    const std::vector<ObjectId> made = battery.burst(
        cluster_of(fused_shot(), {1, 0, 3, 100, 0, 0, 0}), 1,
        [&](Projectile&) { battery.state.objects.get<EventListener>(battery.launcher).keys.second = 26; });
    CHECK(made.empty());
    CHECK(battery.noted("a shot's fragments without their launcher"));
}

namespace {

using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using Sound = wh::ids::Sound;

SoundSlot flight_slot(ObjectId id) { return {.owner = id, .field = 1}; }

// The stops of the flight slot, leaving out the digging slot's every frame.
std::vector<SoundStopped> flight_stops(const testing::TestWorld& world) {
    std::vector<SoundStopped> found;

    for (const SoundStopped& stop : world.events.told<SoundStopped>()) {
        if (stop.slot.field == 1) {
            found.push_back(stop);
        }
    }

    return found;
}

// A match seed whose first draw on frame 0 has `byte` as its third byte.
std::uint32_t seed_drawing(std::uint32_t byte) {
    for (std::uint32_t seed = 1;; ++seed) {
        if (((wh::math::MatchRandom(seed).next(0) >> 16) & 0xFF) == byte) {
            return seed;
        }
    }
}

}  // namespace

TEST_CASE("a first shot queues its launch sound where it is launched, and starts its loop in flight", "[projectile]") {
    for (const std::int32_t cycle : {0, 1}) {
        INFO("cycle " << cycle);
        Range range;
        ShotConfig shot = fused_shot();
        shot.cycle_length = 1;
        shot.flight_sound = 0x10027;
        WeaponDef weapon = weapon_of(shot, shot);
        change_shots(weapon, [](ShotSet& shots) { shots.fragments[1] = 9; });  // the first shot's launch sound
        LaunchParams launch = launch_at(20, 10);
        launch.cycle = cycle;
        const ObjectId id = range.fire(weapon, launch);
        REQUIRE(id != NO_OBJECT);
        const auto queued = range.events.told<SoundQueued>();
        REQUIRE(queued.size() == (cycle == 0 ? 1U : 0U));

        if (cycle == 0) {
            CHECK(queued[0].sound == Sound{EffectSample{9}});
            CHECK(queued[0].priority == 5);
            CHECK(queued[0].source == SoundSource{.from = Heard::POINT, .x = px(20), .y = px(10), .object = NO_OBJECT});
        }

        const auto started = range.events.told<SoundStarted>();
        REQUIRE(started.size() == 1);
        CHECK(started[0].sound == Sound{EffectSample{0x27}});
        CHECK(started[0].loop);
        CHECK(started[0].retry_while_silent);
        CHECK(started[0].priority == 4);
        CHECK(started[0].volume == px(1));
        CHECK(started[0].slot == flight_slot(id));
        CHECK(started[0].source.object == id);
    }

    // Without them there is neither.
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.events.told<SoundQueued>().empty());
    CHECK(range.events.told<SoundStarted>().empty());
}

TEST_CASE("a projectile's frame lets its loop in flight go once finished, and its fuse running out stops it",
          "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 30;
    const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    CHECK(range.events.told<SoundSlotReleased>().size() == 1);
    CHECK(flight_stops(range).empty());
    range.frame(id);
    const auto stopped = flight_stops(range);
    REQUIRE(stopped.size() == 1);
    CHECK(stopped[0].slot == flight_slot(id));
    CHECK(range.events.told<SoundSlotReleased>().back().slot == flight_slot(id));
}

TEST_CASE("a ticking fuse makes the nearest worm's team call out a line a draw picks", "[projectile]") {
    struct Case {
        std::int32_t version;
        std::int32_t sprite;
        SpeechCategory line;
    };

    // The draw's third byte is 3: the fourth line when there are four, the
    // first of three.
    for (const Case& test : {Case{35, 0, SpeechCategory::GRENADE}, Case{34, 0, SpeechCategory::RUN_AWAY},
                             Case{44, 0, SpeechCategory::RUN_AWAY}, Case{44, 50, SpeechCategory::GRENADE},
                             Case{44, 56, SpeechCategory::GRENADE}}) {
        INFO("logic version " << test.version << " sprite " << test.sprite);
        Range range;
        range.state.settings.logic_version = test.version;
        range.state.data.random.match_random = seed_drawing(3);
        ShotConfig shot = fused_shot();
        shot.fuse_ms = 810;
        shot.sprite = test.sprite;
        shot.explosion_size = 8;  // within 16 pixels
        WeaponDef weapon = weapon_of(shot);
        change_shots(weapon, [](ShotSet& shots) { shots.fuse_ticks = 1; });
        range.place_worm(1, 1, 25, 20);  // 5 across and 10 down: 15
        range.place_worm(2, 1, 30, 10);  // 10 across: nearest
        const ObjectId id = range.fire(weapon, launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.frame(id);
        const auto queued = range.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == Sound{SpeechLine{.team = 2, .line = test.line}});
        CHECK(queued[0].priority == 3);
        CHECK(queued[0].source.object == id);
    }
}

TEST_CASE("a ticking fuse with no worm nearest within reach is called out by nobody", "[projectile]") {
    for (const std::int32_t size : {7, 8}) {
        INFO("explosion size " << size);
        Range range;
        ShotConfig shot = fused_shot();
        shot.fuse_ms = 810;
        shot.explosion_size = size;
        WeaponDef weapon = weapon_of(shot);
        change_shots(weapon, [](ShotSet& shots) { shots.fuse_ticks = 1; });
        range.place_worm(1, 1, 36, 10);
        // A stone among the moving worms is nearer, but it is no worm.
        range.add_stone(20, 12, layer_bit(Layer::LANDSCAPE), Layer::MOVING_WORMS);
        range.place_worm(2, 1, 20, 300);
        const ObjectId id = range.fire(weapon, launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.frame(id);
        CHECK(range.events.told<SoundQueued>().empty());
    }

    // Without the stone, the worm 16 pixels away is within twice 8.
    Range range;
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 810;
    shot.explosion_size = 8;
    WeaponDef weapon = weapon_of(shot);
    change_shots(weapon, [](ShotSet& shots) { shots.fuse_ticks = 1; });
    range.place_worm(1, 1, 36, 10);
    range.place_worm(2, 1, 20, 300);
    const ObjectId id = range.fire(weapon, launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    const auto queued = range.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(std::get<SpeechLine>(queued[0].sound).team == 1);
}

TEST_CASE("the delay after the fuse queues its sound once, at priority 4", "[projectile]") {
    Range range;
    ShotConfig shot = fused_shot();
    shot.fuse_ms = 0;
    shot.delay_ms = 60;
    shot.delay_sound = 0x68;
    LaunchParams launch = launch_at(20, 10);
    launch.fuse_ms = 0;
    const ObjectId id = range.fire(weapon_of(shot), launch);
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    range.frame(id);
    const auto queued = range.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == Sound{EffectSample{0x68}});
    CHECK(queued[0].priority == 4);
    CHECK(queued[0].source.object == id);
}

TEST_CASE("a projectile falling into the water faster than a pixel a frame splashes, once", "[projectile]") {
    for (const std::int32_t fall : {0x10001, 0x10000, -0x10001}) {
        INFO("fall " << fall);
        Range range;
        const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        EntityBlock& entity = range.projectile(id).entity.block;
        entity.halve_impulse = 1;
        entity.speed_y = Fixed::from_raw(fall);
        range.frame(id);
        entity.speed_y = Fixed::from_raw(fall);
        range.frame(id);
        CHECK(range.block(id).in_water_announced == 1);
        const auto queued = range.events.told<SoundQueued>();
        REQUIRE(queued.size() == (fall == 0x10000 ? 0U : 1U));

        if (!queued.empty()) {
            CHECK(queued[0].sound == Sound{EffectSample::SPLASH});
            CHECK(queued[0].priority == 5);
        }

        entity.halve_impulse = 0;
        range.frame(id);
        CHECK(range.block(id).in_water_announced == 0);
    }
}

TEST_CASE("a projectile that drowns stops its loop in flight, once", "[projectile]") {
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.projectile(id).entity.block.drowned = 1;
    range.frame(id);
    range.frame(id);
    const auto stopped = flight_stops(range);
    REQUIRE(stopped.size() == 1);
    CHECK(stopped[0].slot == flight_slot(id));
}

namespace {

// A burrowing shot under the ground of a 64 pixel landscape solid from row 5
// down, gone in at (20, 10) at (2, -1) pixels a frame, in a world without
// gravity unless given; the hole's cut is a pixel.
struct Burrow {
    Range range;
    ObjectId id = NO_OBJECT;

    explicit Burrow(std::int32_t version = 500, std::int32_t gravity = 0) {
        range.state.settings.logic_version = version;
        range.state.world.water.gravity = gravity;
        range.state.data.frame.water_level = 60;
        range.state.landscape.clip_right = 64;
        range.state.landscape.clip_bottom = 64;
        range.state.setup.landscape_cuts[1] = testing::solid_shape(1, 1);
        range.state.setup.shapes[4] = testing::solid_shape(1, 1);
        ShotConfig shot = fused_shot();
        shot.flight = Flight::BURROWING;
        id = range.fire(weapon_of(shot), launch_at(20, 3));
        range.solid(0, 5, 64, 64);
        ProjectileBlock& dig = range.block(id);
        dig.dig_frames = 10;
        dig.dig_x = px(20);
        dig.dig_y = px(10);
        dig.dig_speed_x = px(2);
        dig.dig_speed_y = px(-1);
    }

    ProjectileBlock& block() { return range.block(id); }

    EntityBlock& body() { return range.projectile(id).entity.block; }

    void frame() { range.frame(id); }
};

}  // namespace

TEST_CASE("a burrowing shot underground follows its path a tenth at a time, cutting its hole", "[projectile]") {
    Burrow burrow;
    burrow.range.state.data.frame.frame = 1;
    burrow.frame();
    // A tenth along: (20.2, 9.9), heading for (20.4, 9.8).
    CHECK(burrow.block().dig_time == 6553);
    CHECK(burrow.body().x.raw() == px(20).raw() + 2 * 6553);
    CHECK(burrow.body().y.raw() == px(10).raw() - 6553);
    CHECK(burrow.body().speed_x.raw() == 2 * 6553);
    CHECK_FALSE(landscape_solid(burrow.range.state, 20, 9));
    // The landscape is all around: it keeps digging.
    CHECK(burrow.block().dig_frames == 10);
    CHECK(burrow.block().surfaced == 0);
}

TEST_CASE("every third frame a burrowing shot throws chips of the landscape it passes", "[projectile]") {
    for (const std::uint32_t frame : {3U, 4U}) {
        CAPTURE(frame);
        Burrow burrow;
        burrow.range.state.data.frame.frame = frame;
        burrow.range.solid(0, 0, 64, 64);
        const std::uint32_t before = burrow.range.state.data.random.match_random;
        burrow.frame();
        CHECK((burrow.range.state.data.random.match_random != before) == (frame % 3 == 0));
    }
}

TEST_CASE("landscape six pixels below a burrowing shot keeps it digging", "[projectile]") {
    Burrow burrow;
    burrow.range.state.data.frame.frame = 1;
    burrow.range.state.landscape.mask = testing::empty_mask(64, 64);
    // The shot is at row 9; only row 15 is landscape.
    burrow.range.solid(0, 15, 64, 16);
    burrow.block().dig_frames = 2;
    burrow.frame();
    CHECK(burrow.block().dig_frames == 10);
}

TEST_CASE("a burrowing shot that meets no landscape for ten frames comes out along its path", "[projectile]") {
    for (const std::int32_t version : {399, 398}) {
        CAPTURE(version);
        Burrow burrow(version, 0x1000);
        burrow.range.state.data.frame.frame = 1;
        burrow.range.state.landscape.mask = testing::empty_mask(64, 64);
        burrow.block().dig_frames = 2;
        burrow.frame();
        CHECK(burrow.block().dig_frames == 1);
        burrow.frame();
        CHECK(burrow.block().dig_frames == 0);
        CHECK(burrow.block().surfaced == 1);
        CHECK(burrow.body().settle_hold == 0);
        // Going up a pixel a frame and across two, it leaves along that path.
        CHECK(burrow.body().speed_y.raw() < 0);
        CHECK(burrow.body().speed_x.raw() > 0);
    }
}

TEST_CASE("a burrowing shot comes out at most 100 pixels a frame up and 2 down, and in the water", "[projectile]") {
    struct Case {
        std::int32_t speed_y;
        std::int32_t expected;
    };

    for (const Case& test : {Case{-500, -0x640000}, Case{50, 0x20000}}) {
        CAPTURE(test.speed_y);
        Burrow burrow;
        burrow.range.state.data.frame.frame = 1;
        burrow.block().dig_speed_y = px(test.speed_y);
        burrow.block().dig_frames = 1;
        burrow.range.state.landscape.mask = testing::empty_mask(64, 64);
        burrow.frame();
        CHECK(burrow.body().speed_y.raw() == test.expected);
    }

    Burrow wet;
    wet.range.state.data.frame.frame = 1;
    wet.range.state.data.frame.water_level = 5;
    wet.frame();
    CHECK(wet.block().surfaced == 1);
}

TEST_CASE("a burrowing shot coming out level, where WA.exe divides by zero, leaves at the speed it dug with",
          "[projectile]") {
    Burrow burrow;
    burrow.range.state.data.frame.frame = 1;
    burrow.block().dig_speed_y = {};
    burrow.block().dig_frames = 1;
    burrow.range.state.landscape.mask = testing::empty_mask(64, 64);
    burrow.frame();
    CHECK(burrow.range.state.deviations.taken == std::vector{Deviation::BURROW_SURFACES_LEVEL});
    CHECK(burrow.block().surfaced == 1);
    CHECK(burrow.body().speed_y == Fixed{});
    CHECK(burrow.range.state.unported.parts.empty());
}

TEST_CASE("before logic version 95 a burrowing shot's fall is worked out at a lower precision", "[projectile]") {
    for (const std::int32_t version : {94, 95}) {
        CAPTURE(version);
        Burrow burrow(version, 0x50000);
        burrow.range.state.data.frame.frame = 1;
        burrow.frame();
        // 5 * 0.1^2 / 2 down from the path's line.
        CHECK(std::abs(burrow.body().y.raw() - (px(10).raw() - 6553 + 1638)) <= 2);
    }
}

TEST_CASE("a burrowing shot that cannot move where its path goes explodes", "[projectile]") {
    Burrow burrow;
    burrow.range.state.data.frame.frame = 1;
    burrow.range.state.landscape.indestructible = true;
    burrow.frame();
    CHECK(burrow.body().state == 1);
}

TEST_CASE("a projectile not underground does nothing of a burrowing shot's frame", "[projectile]") {
    Burrow burrow;
    burrow.block().dig_frames = 0;
    burrow.range.state.data.frame.frame = 1;
    burrow.frame();
    CHECK(burrow.block().dig_time == 0);
}

TEST_CASE("a projectile that is gone stops both its loops, then its own sound", "[projectile]") {
    Range range;
    range.solid(20, 10, 21, 11);
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    CHECK(range.gone(id));
    const auto stopped = range.events.told<SoundStopped>();
    REQUIRE(stopped.size() == 3);
    CHECK(stopped[0].slot == flight_slot(id));
    CHECK(stopped[1].slot == SoundSlot{.owner = id, .field = 2});
    // The base destructor's.
    CHECK(stopped[2].slot == SoundSlot{.owner = id, .field = ENTITY_SOUND_FIELD});
}

TEST_CASE("sprite 74's explosion smashes a vase, heard from the shot", "[projectile]") {
    for (const std::int32_t sprite : {74, 73}) {
        INFO("sprite " << sprite);
        Range range;
        range.solid(20, 10, 21, 11);
        ShotConfig shot = fused_shot();
        shot.sprite = sprite;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        const auto queued = range.events.told<SoundQueued>();
        REQUIRE(queued.size() == (sprite == 74 ? 1U : 0U));

        if (!queued.empty()) {
            CHECK(queued[0].sound == Sound{EffectSample::VASE_SMASH});
            CHECK(queued[0].priority == 5);
            CHECK(queued[0].source.object == id);
        }
    }
}

TEST_CASE("a shot's fire fragments whoosh where it explodes", "[projectile]") {
    Range range;
    range.solid(20, 10, 21, 11);
    const ObjectId id = range.fire(weapon_of(fused_shot(), {}, 2), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    const auto queued = range.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == Sound{EffectSample::PETROL});
    CHECK(queued[0].priority == 5);
    CHECK(queued[0].source == SoundSource{.from = Heard::POINT, .x = px(20), .y = px(10), .object = NO_OBJECT});
}

TEST_CASE("a bouncing shot's hit plays its bounce sound as loud as a fifth of its speed", "[projectile]") {
    struct Case {
        Flight flight;
        std::int32_t sound;
        std::size_t started;
    };

    for (const Case& test : {Case{Flight::BALLISTIC, 0x2A, 1}, Case{Flight::UNKNOWN_5, 0x2A, 1},
                             Case{Flight::BALLISTIC, 0, 0}, Case{Flight::NONE, 0x2A, 0}}) {
        INFO("flight " << std::to_underlying(test.flight) << " sound " << test.sound);
        Range range;
        ShotConfig shot = fused_shot();
        shot.flight = test.flight;
        shot.unknown_1 = test.sound;
        LaunchParams launch = launch_at(20, 10);
        launch.speed_x = px(-2);
        launch.speed_y = px(4);
        const ObjectId id = range.fire(weapon_of(shot), launch);
        REQUIRE(id != NO_OBJECT);
        CHECK(range.hit(id, range.landscape, HitSide::RIGHT));
        const auto started = range.events.told<SoundStarted>();
        REQUIRE(started.size() == test.started);

        if (started.empty()) {
            continue;
        }

        CHECK(started[0].sound == Sound{EffectSample{0x2A}});
        CHECK_FALSE(started[0].loop);
        CHECK(started[0].priority == 0);
        CHECK(started[0].volume == Fixed::from_raw(6 * 0x10000 / 5));
        CHECK(started[0].slot == SoundSlot{.owner = id, .field = ENTITY_SOUND_FIELD});
    }
}

TEST_CASE("a burrowing shot digging holds its digging loop; out of the ground it stops", "[projectile]") {
    Burrow burrow;
    burrow.range.state.data.frame.frame = 1;
    burrow.block().shot.friction_percent = 0x10026;  // its digging loop, as a burrowing shot reads it
    burrow.frame();
    REQUIRE(burrow.block().dig_frames == 10);
    const auto started = burrow.range.events.told<SoundStarted>();
    const auto digging = std::ranges::find_if(started, [](const SoundStarted& sound) { return sound.slot.field == 2; });
    REQUIRE(digging != started.end());
    CHECK(digging->sound == wh::ids::Sound{wh::ids::EffectSample::MOLE_BOMB_DIGGING_LOOP});
    CHECK(digging->loop);
    CHECK(digging->unless_held);
    CHECK(digging->retry_while_silent);
    CHECK(digging->priority == 4);

    // A shot not digging stops the loop, leaving one kept for later alone.
    Range range;
    const ObjectId id = range.fire(weapon_of(fused_shot()), launch_at(20, 10));
    REQUIRE(id != NO_OBJECT);
    range.frame(id);
    const auto stopped = range.events.told<SoundStopped>();
    const auto stop = std::ranges::find_if(stopped, [](const SoundStopped& sound) { return sound.slot.field == 2; });
    REQUIRE(stop != stopped.end());
    CHECK(stop->keep_waiting);
    CHECK(stop->slot.owner == id);
}

TEST_CASE("a trail's puffs take the shot's smoke, or its second trail's once it homes", "[projectile]") {
    for (const std::int32_t homing : {0, 1}) {
        Range range;
        ShotConfig shot = fused_shot();
        shot.trail_rate = 25;
        shot.trail_kind = 0x83;
        shot.trail_scale = 4;
        shot.bounce_directions = 25;
        shot.unknown_1 = 0x84;
        shot.reflect_percent = 6;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        range.block(id).homing_started = homing;
        range.frame(id);
        const auto told = range.events.told<TrailLeft>();
        REQUIRE(told.size() == 1);
        CHECK(told[0].sprite == (homing != 0 ? 0x84 : 0x83));
        CHECK(told[0].scale == (homing != 0 ? 6 : 4));
    }
}

TEST_CASE("a shot of spin mode 4, 5 or 6 turns its sprite by its spin rate each frame", "[projectile]") {
    struct Case {
        std::int32_t spin_mode;
        std::int32_t second_spin;  // the homing look's
        bool homing;
        std::int32_t share;  // 0: no turn
    };

    for (const Case test : {Case{4, 50, false, 100}, Case{5, 50, false, 50}, Case{6, 50, false, 25},
                            Case{3, 50, false, 0}, Case{7, 50, false, 0}, Case{1, 5, true, 50}}) {
        CAPTURE(test.spin_mode, test.homing);
        Range range;
        ShotConfig shot = fused_shot();
        shot.spin_mode = test.spin_mode;
        shot.friction_percent = test.second_spin;
        const ObjectId id = range.fire(weapon_of(shot), launch_at(20, 10));
        REQUIRE(id != NO_OBJECT);
        ProjectileBlock& block = range.block(id);
        block.homing_started = test.homing ? 1 : 0;
        block.spin_rate = 0x10276;
        range.frame(id);
        const std::vector<ShotSpun> spun = range.events.told<ShotSpun>();

        if (test.share == 0) {
            CHECK(spun.empty());
            continue;
        }

        CHECK(spun == std::vector{ShotSpun{.shot = id, .turn = 0x10276 / test.share}});
    }
}
