// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/explosions.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <variant>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::time_sprites;

namespace {

// A message to worm 1 of team 1 through its handler.
void send(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.worm_id(1, 1), Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

std::uint32_t after_draws(int draws) {
    wh::math::MatchRandom random(0);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(0);
    }

    return random.state();
}

// Two entity handles in use: slot 5 the newest, the worm's slot 7 one older.
void hold_handles(TestMatch& match) {
    HandleRegistry& registry = match.state.data.handles;
    registry.next_handle = 2;
    registry.slot_to_handle[0] = 5;
    registry.slot_to_handle[1] = 7;
    registry.handle_to_slot[5] = 0;
    registry.handle_to_slot[7] = 1;
    match.worm(1, 1).block.handle_slot = 7;
}

bool camera_on_worm(const TestMatch& match) {
    const HandleRegistry& registry = match.state.data.handles;
    return registry.handle_to_slot[7] == 0 && registry.handle_to_slot[5] == 1;
}

// The worm's stream blocks as bytes, to show a message left them alone.
struct Snapshot {
    std::array<std::uint8_t, sizeof(EntityBlock)> entity;
    std::array<std::uint8_t, sizeof(WormBlock)> block;
    std::array<std::uint8_t, sizeof(AnimationBlock)> animation;

    explicit Snapshot(const Worm& worm)
        : entity(std::bit_cast<decltype(entity)>(worm.entity.block))
        , block(std::bit_cast<decltype(block)>(worm.block))
        , animation(std::bit_cast<decltype(animation)>(worm.animation)) {}

    friend bool operator==(const Snapshot&, const Snapshot&) = default;
};

}  // namespace

TEST_CASE("message PRE_PHYSICS keeps where an idle worm stands under the idle-position rule", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.settings.capture_idle_position = true;
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.idle_x == worm.entity.block.x.raw());
    CHECK(worm.unhashed.idle_y == worm.entity.block.y.raw());
    CHECK(worm.unhashed.captured == 0);
    worm.entity.block.state = std::to_underlying(WormState::IDLE_BLOCKED);
    worm.entity.block.x = Fixed::from_int(140);
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.idle_x == Fixed::from_int(140).raw());
}

TEST_CASE("the frame after a worm went back keeps its old idle position", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.settings.capture_idle_position = true;
    worm.unhashed.idle_x = Fixed::from_int(50).raw();
    worm.unhashed.captured = 1;
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.idle_x == Fixed::from_int(50).raw());
    CHECK(worm.unhashed.captured == 0);
    // With floor-shift rounding it takes the new one at once.
    match.state.settings.early_emulation = true;
    worm.unhashed.captured = 1;
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.idle_x == worm.entity.block.x.raw());
    CHECK(worm.unhashed.captured == 0);
}

TEST_CASE("a flung worm under the idle-position rule may go back again", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.settings.capture_idle_position = true;
    worm.entity.block.state = std::to_underlying(WormState::KNOCKED);
    worm.unhashed.captured = 1;
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.captured == 1);
    CHECK(worm.unhashed.idle_x == 0);
    worm.entity.block.projectile_physics = 1;
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.captured == 0);
    CHECK(worm.unhashed.idle_x == 0);
}

TEST_CASE("without the idle-position rule message PRE_PHYSICS keeps no position", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.unhashed.captured = 1;
    send(match, MessageId::PRE_PHYSICS);
    CHECK(worm.unhashed.idle_x == 0);
    CHECK(worm.unhashed.captured == 1);
}

TEST_CASE("under the scheme's wind a flung worm feels the field's pull and the drag", "[worm]") {
    // The wind pushes a pixel across through half its push; the drag keeps
    // 0xF000 of the speed, divided, or with the floor shift shifted.
    for (const bool floor_shift : {false, true}) {
        TestMatch match({1});
        Settings& settings = match.state.settings;
        settings.wind_push = 0x8000;
        settings.wind_push_on_worms = true;
        settings.air_drag = 0x1000;
        settings.air_drag_on_worms = true;
        settings.early_emulation = floor_shift;
        match.state.world.water.wind = 0x20000;
        EntityBlock& block = match.worm(1, 1).entity.block;
        block.state = std::to_underlying(WormState::KNOCKED);
        block.projectile_physics = 1;
        block.speed_scale = Fixed::from_raw(0x10000);
        block.gravity_scale = Fixed::from_raw(0x10000);
        block.speed_x = Fixed::from_raw(-0x10001);
        block.speed_y = Fixed::from_raw(0x20000);
        send(match, MessageId::PRE_PHYSICS);
        CAPTURE(floor_shift);
        CHECK(block.speed_x == Fixed::from_raw(floor_shift ? -1 : 0));
        CHECK(block.speed_y == Fixed::from_raw(0x1E000));
        CHECK(block.gravity_scale == Fixed{});
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("under the scheme's wind a worm off the bungee feels full gravity", "[worm]") {
    struct Case {
        WindDelivery delivery;
        std::uint32_t push;
        std::uint32_t drag;
        WormState state;
        std::int32_t gravity_scale;
    };

    const std::array cases{Case{WindDelivery::PLAIN, 0, 0, WormState::KNOCKED, 0x10000},
                           Case{WindDelivery::NONE, 1, 0, WormState::KNOCKED, 0x10000},
                           Case{WindDelivery::NONE, 0, 1, WormState::KNOCKED, 0x10000},
                           Case{WindDelivery::NONE, 0, 0, WormState::KNOCKED, 0},
                           Case{WindDelivery::PLAIN, 0, 0, WormState::BUNGEE, 0}};
    for (const Case& entry : cases) {
        TestMatch match({1});
        match.state.settings.wind_delivery = entry.delivery;
        match.state.settings.wind_push = entry.push;
        match.state.settings.air_drag = entry.drag;
        EntityBlock& block = match.worm(1, 1).entity.block;
        block.state = std::to_underlying(entry.state);
        block.gravity_scale = {};
        send(match, MessageId::PRE_PHYSICS);
        CAPTURE(entry.delivery, entry.push, entry.drag, entry.state);
        CHECK(block.gravity_scale == Fixed::from_raw(entry.gravity_scale));
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("a flung worm at the radial wind field's centre is noted", "[worm]") {
    TestMatch match({1});
    match.state.settings.wind_delivery = WindDelivery::RADIAL;
    EntityBlock& block = match.worm(1, 1).entity.block;
    block.state = std::to_underlying(WormState::KNOCKED);
    block.projectile_physics = 1;
    block.x = {};
    block.y = {};
    send(match, MessageId::PRE_PHYSICS);
    CHECK(noted(match.state, "a flung worm at the radial wind field's centre"));
}

TEST_CASE("message FRAME runs the worm's frame and lets the turn go once the weapon is away", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    const Worm& worm = match.worm(1, 1);
    match.record(1, 1).turn_running = 1;
    send(match, MessageId::FRAME);
    CHECK(match.record(1, 1).turn_running == 0u);
    // The frame ran: the idle worm took up its idle animation.
    CHECK(worm.animation.glyph == 185);
}

TEST_CASE("a weapon move, a cooldown or a weapon out keeps the turn running through the frame", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.record(1, 1).turn_running = 1;
    worm.block.rope_flying = 1;
    worm.block.rope_max_reach = 100;
    worm.block.rope_angle = 0x8000;
    send(match, MessageId::FRAME);
    CHECK(match.record(1, 1).turn_running == 1u);
    CHECK(worm.block.rope_flying == 1);
    worm.block.rope_flying = 0;
    worm.block.repeat_count = 1;
    send(match, MessageId::FRAME);
    CHECK(match.record(1, 1).turn_running == 1u);
    // With nothing in hand the burst moves on without a shot.
    CHECK(worm.block.repeat_number == 1);
    worm.block.repeat_count = 0;
    worm.entity.block.state = std::to_underlying(WormState::CHARGING);
    send(match, MessageId::FRAME);
    CHECK(match.record(1, 1).turn_running == 1u);
}

TEST_CASE("a team flag draws from the match's generator every frame from logic version 84", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    match.state.data.teams.teams[0].flags = 4;
    send(match, MessageId::FRAME);
    CHECK(match.state.data.random.match_random == after_draws(1));
    match.state.settings.logic_version = 83;
    send(match, MessageId::FRAME);
    CHECK(match.state.data.random.match_random == after_draws(1));
    match.state.settings.logic_version = 400;
    match.state.data.teams.teams[0].flags = 0;
    send(match, MessageId::FRAME);
    CHECK(match.state.data.random.match_random == after_draws(1));
}

TEST_CASE("a worm its frame takes out of the match does nothing more", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    match.state.data.teams.teams[0].flags = 4;
    // At the map's bottom.
    match.worm(1, 1).entity.block.y = Fixed::from_int(1000);
    send(match, MessageId::FRAME);
    CHECK(match.state.objects.at(match.worm_id(1, 1)).removed);
    // Its last words drew once; the team flag's draw did not follow.
    CHECK(match.state.data.random.match_random == after_draws(1));
}

TEST_CASE("drawing and the aim display's smoothing change nothing", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.speed_x = Fixed::from_int(1);
    worm.block.left_held = 1;
    const Snapshot before(worm);

    for (const MessageId id : {MessageId::RENDER, MessageId::PRESENTATION, MessageId::WEAPON_USED}) {
        send(match, id);
        CAPTURE(id);
        CHECK(Snapshot(worm) == before);
    }

    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the arrow keys mark the frame's direction and the facing keys turn the worm", "[worm]") {
    TestMatch match({1});
    const WormBlock& block = match.worm(1, 1).block;
    send(match, MessageId::WALK_LEFT);
    CHECK(block.left_held == 1u);
    send(match, MessageId::WALK_RIGHT);
    CHECK(block.right_held == 1u);
    // Up and down are marked even on an inactive worm.
    send(match, MessageId::AIM_UP);
    CHECK(block.up_held == 1u);
    send(match, MessageId::AIM_DOWN);
    CHECK(block.down_held == 1u);
    send(match, MessageId::FACE_LEFT);
    CHECK(block.facing == -1);
    send(match, MessageId::FACE_RIGHT);
    CHECK(block.facing == 1);
}

TEST_CASE("a key restarts the idle count, turns the camera to the worm and tells the manager", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    hold_handles(match);
    worm.block.idle_ticks = 7;
    send(match, MessageId::WALK_LEFT);
    CHECK(worm.block.idle_ticks == 0);
    CHECK(camera_on_worm(match));
    // Message KEY_PRESSED: the manager hides the panel later; it comes back down to
    // the worm, whose crate scan starts.
    CHECK(match.manager().frame.panel_hide_delay == 50);
    CHECK(worm.block.pickup_scan_pending == 1u);
    // The first key of a turn counts the turn as played.
    CHECK(match.record(1, 1).turns_played == 1u);
    CHECK(worm.block.turn_counted == 1u);
    send(match, MessageId::WALK_RIGHT);
    CHECK(match.record(1, 1).turns_played == 1u);
}

TEST_CASE("every key but up and down counts; those only on an active worm", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const MessageId id : {MessageId::WALK_LEFT, MessageId::WALK_RIGHT, MessageId::FACE_LEFT, MessageId::FACE_RIGHT,
                               MessageId::JUMP, MessageId::BACKFLIP}) {
        worm.entity.block.state = std::to_underlying(WormState::IDLE);
        worm.block.idle_ticks = 7;
        send(match, id);
        CAPTURE(id);
        CHECK(worm.block.idle_ticks == 0);
    }

    for (const MessageId id : {MessageId::AIM_UP, MessageId::AIM_DOWN}) {
        match.manager().frame.panel_hide_delay = 0;
        worm.block.idle_ticks = 7;
        worm.block.active = 0;
        send(match, id);
        CAPTURE(id);
        CHECK(worm.block.idle_ticks == 7);
        CHECK(match.manager().frame.panel_hide_delay == 0);
        worm.block.active = 1;
        send(match, id);
        CHECK(worm.block.idle_ticks == 0);
        CHECK(match.manager().frame.panel_hide_delay == 50);
    }
}

TEST_CASE("an armed position lock takes hold at a key", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    send(match, MessageId::WALK_LEFT);
    CHECK(worm.block.position_lock_state == PositionLock::OFF);
    worm.block.position_lock_state = PositionLock::ARMED;
    send(match, MessageId::WALK_LEFT);
    CHECK(worm.block.position_lock_state == PositionLock::HOLDING);
    CHECK(worm.block.position_lock_x == worm.entity.block.x.raw());
    CHECK(worm.block.position_lock_y == worm.entity.block.y.raw());
}

TEST_CASE("the jump key winds a jump up from standing, walking or aiming", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state :
         {WormState::IDLE, WormState::WALKING, WormState::AIMING, WormState::STUCK, WormState::IDLE_BLOCKED}) {
        worm.entity.block.state = std::to_underlying(state);
        worm.block.jump_direction = 0;
        worm.block.backflip = 1;
        send(match, MessageId::JUMP);
        CAPTURE(state);
        CHECK(state_of(worm) == WormState::JUMP_WIND_UP);
        CHECK(worm.block.jump_direction == 1);
        CHECK(worm.block.backflip == 0);
    }

    // Pressed again during the wind-up, the jump goes backwards.
    send(match, MessageId::JUMP);
    CHECK(state_of(worm) == WormState::JUMP_WIND_UP);
    CHECK(worm.block.jump_direction == -1);
}

TEST_CASE("the jump key of a knocked worm keeps it knocked", "[worm]") {
    for (const std::uint8_t super_weapons : {std::uint8_t{0}, std::uint8_t{1}}) {
        TestMatch match({1});
        match.state.settings.super_weapons = static_cast<SuperWeapons>(super_weapons);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::KNOCKED);
        send(match, MessageId::JUMP);
        CHECK(state_of(worm) == WormState::KNOCKED);
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("the jump key lets go of the jet pack", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    match.state.settings.fall_damage = 7;
    // Its sideways speed goes; with nothing else moving it, it stands.
    entity.state = std::to_underlying(WormState::JET_PACK);
    entity.speed_x = Fixed::from_int(5);
    send(match, MessageId::JUMP);
    CHECK(entity.speed_x == Fixed());
    CHECK(worm_state_of(entity) == WormState::IDLE);
    entity.state = std::to_underlying(WormState::JET_PACK);
    entity.speed_y = Fixed::from_int(1);
    send(match, MessageId::JUMP);
    CHECK(worm_state_of(entity) == WormState::FALLING);
    CHECK(worm.block.fall_damage == 7u);
    // The scheme can have it stand wherever it lets go.
    match.state.settings.jet_pack_release_stands = true;
    entity.state = std::to_underlying(WormState::JET_PACK);
    send(match, MessageId::JUMP);
    CHECK(worm_state_of(entity) == WormState::IDLE);
}

TEST_CASE("the jump key lets go of the rope, which is knocked flying", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.settings.fall_damage = 7;
    worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
    worm.entity.block.angle = 0x7000;
    send(match, MessageId::JUMP);
    CHECK(state_of(worm) == WormState::KNOCKED);
    CHECK(worm.block.fall_damage == 7u);
    // It keeps the swing it had when the key came, turned half round and
    // held between 0x6666 and 0x9999, though the knock resets the angle:
    // 0x7000 turns to 0xF000, held at 0x9999.
    CHECK(worm.entity.block.angle == 0u);
    CHECK(worm.block.rope_angle == 0x9999);

    struct Swing {
        std::uint32_t angle;
        std::int32_t kept;
    };

    for (const Swing swing : {Swing{0xD000, 0x6666}, Swing{0xF000, 0x7000}, Swing{0x0000, 0x8000}}) {
        worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
        worm.entity.block.angle = swing.angle;
        send(match, MessageId::JUMP);
        CAPTURE(swing.angle);
        CHECK(worm.block.rope_angle == swing.kept);
    }
}

TEST_CASE("the jump key lets go of the bungee with its push", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.settings.fall_damage = 7;
    worm.entity.block.state = std::to_underlying(WormState::BUNGEE);
    worm.block.bungee_stretch = 0x30000;
    send(match, MessageId::JUMP);
    CHECK(state_of(worm) == WormState::KNOCKED);
    // Divided by the worm's mass of 1.
    CHECK(worm.entity.block.speed_y == Fixed::from_raw(0x30000));
    CHECK(worm.block.fall_damage == 7u);
}

TEST_CASE("the jump key closes the parachute", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.settings.fall_damage = 7;
    worm.entity.block.state = std::to_underlying(WormState::PARACHUTE);
    send(match, MessageId::JUMP);
    CHECK(state_of(worm) == WormState::IDLE);
    worm.entity.block.state = std::to_underlying(WormState::PARACHUTE);
    worm.entity.block.speed_y = Fixed::from_int(1);
    send(match, MessageId::JUMP);
    CHECK(state_of(worm) == WormState::FALLING);
    CHECK(worm.block.fall_damage == 7u);
}

TEST_CASE("the jump key does nothing in the other states", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FALLING);
    worm.block.jump_direction = 5;
    send(match, MessageId::JUMP);
    CHECK(state_of(worm) == WormState::FALLING);
    CHECK(worm.block.jump_direction == 5);
}

TEST_CASE("a worm that cannot walk only lets go of the jet pack and the parachute", "[worm]") {
    struct Case {
        std::int32_t version;
        WormState state;
        std::int32_t projectile;
        WormState expected;
    };

    const std::array cases{
        Case{400, WormState::IDLE, 0, WormState::IDLE},
        Case{400, WormState::JET_PACK, 0, WormState::IDLE},
        Case{400, WormState::PARACHUTE, 0, WormState::IDLE},
        // Before logic version 30 not even those.
        Case{29, WormState::JET_PACK, 0, WormState::JET_PACK},
        // A flung worm jumps all the same.
        Case{400, WormState::IDLE, 1, WormState::JUMP_WIND_UP},
    };

    for (const Case& entry : cases) {
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = match.worm(1, 1);
        match.state.settings.logic_version = entry.version;
        worm.block.cannot_walk = 1;
        worm.entity.block.state = std::to_underlying(entry.state);
        worm.entity.block.projectile_physics = entry.projectile;
        send(match, MessageId::JUMP);
        CAPTURE(entry.version, entry.state, entry.projectile);
        CHECK(state_of(worm) == entry.expected);
    }
}

TEST_CASE("the backspace key winds a jump up from standing, walking or aiming", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state :
         {WormState::IDLE, WormState::WALKING, WormState::AIMING, WormState::STUCK, WormState::IDLE_BLOCKED}) {
        worm.entity.block.state = std::to_underlying(state);
        worm.block.jump_direction = 1;
        worm.block.backflip = 1;
        send(match, MessageId::BACKFLIP);
        CAPTURE(state);
        CHECK(state_of(worm) == WormState::JUMP_WIND_UP);
        CHECK(worm.block.jump_direction == 0);
        CHECK(worm.block.backflip == 0);
    }
}

TEST_CASE("the backspace key pressed again during its wind-up makes a backflip", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::JUMP_WIND_UP);
    send(match, MessageId::BACKFLIP);
    CHECK(worm.block.backflip == 1);
    CHECK(state_of(worm) == WormState::JUMP_WIND_UP);
    // Not during the jump key's wind-up.
    worm.block.backflip = 0;
    worm.block.jump_direction = 1;
    send(match, MessageId::BACKFLIP);
    CHECK(worm.block.backflip == 0);
    // Nor in another state.
    worm.entity.block.state = std::to_underlying(WormState::FALLING);
    worm.block.jump_direction = 0;
    send(match, MessageId::BACKFLIP);
    CHECK(worm.block.backflip == 0);
    CHECK(state_of(worm) == WormState::FALLING);
}

TEST_CASE("a worm that cannot walk ignores the backspace key", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.block.cannot_walk = 1;
    worm.block.idle_ticks = 7;
    send(match, MessageId::BACKFLIP);
    CHECK(state_of(worm) == WormState::IDLE);
    // The key still counted.
    CHECK(worm.block.idle_ticks == 0);
}

TEST_CASE("message LOCK_FACING locks the worm's facing for the frame", "[worm]") {
    TestMatch match({1});
    send(match, MessageId::LOCK_FACING);
    CHECK(match.worm(1, 1).block.facing_locked == 1u);
}

TEST_CASE("an explosion reaches the worm where it stands", "[worm]") {
    TestMatch match({2, 1});
    const EntityBlock& entity = match.worm(1, 1).entity.block;
    // Ten pixels below it, strength 30, from team 2: a hit of 25.
    send(match, MessageId::EXPLOSION, {1, entity.x.raw(), (entity.y + Fixed::from_int(10)).raw(), 100, 30, 0, 2});
    CHECK(match.record(1, 1).health == 75);
}

TEST_CASE("an explosion's warning readies a worm flying near it", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    // An arc of two steps of 8 pixels up: its second point is 60 pixels from
    // the blast, within the 64 a strength of 30 reaches.
    entity.projectile_physics = 1;
    entity.arc_steps = 2;
    worm.entity.arc = {{1, 0}, {1, 0}};
    entity.arc_a = entity.x;
    entity.arc_b = entity.y;
    send(match, MessageId::EXPLOSION_WARNING,
         {1, entity.x.raw(), (entity.y - Fixed::from_int(68)).raw(), 100, 30, 0, 0});
    CHECK(worm_state_of(entity) == WormState::KNOCKED);
}

TEST_CASE("a weapon's push on a worm strikes it", "[worm]") {
    TestMatch match({1});
    send(match, MessageId::PUSH, {0, 0, 0, 0, -0x30000, 10});
    CHECK(match.record(1, 1).health == 90);
}

TEST_CASE("the cursor's probe moves the worm whose turn it is there and back", "[worm]") {
    struct Case {
        std::int32_t worm_word;
        std::uint32_t has_turn;
        std::uint32_t turn_ending;
        bool probed;
    };

    for (const Case test : {Case{1, 1, 0, true}, Case{2, 1, 0, false}, Case{1, 0, 0, false}, Case{1, 1, 1, false}}) {
        TestMatch match({2});
        Worm& worm = match.worm(1, 1);
        worm.block.has_turn = test.has_turn;
        worm.block.turn_ending = test.turn_ending;
        EntityBlock& entity = worm.entity.block;
        entity.resting = 3;
        const Fixed x = entity.x;
        const Fixed y = entity.y;
        // x 300 and y -20 packed in word 2.
        send(match, MessageId::TARGET_SCAN, {1, test.worm_word, static_cast<std::int32_t>(0xFFEC012Cu)});
        CAPTURE(test.worm_word, test.has_turn, test.turn_ending);
        // The moves leave the worm where it was, and no longer resting.
        CHECK(entity.x == x);
        CHECK(entity.y == y);
        CHECK(entity.resting == (test.probed ? 0 : 3));
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("the cursor's target counts as a key for the worm whose turn it is", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.block.idle_ticks = 9;
    // x 300 and y -20 packed in word 2, the direction -1 and the fourth
    // word 3; without its turn the worm takes neither.
    const auto packed = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(-20)) << 16 |
                                                  static_cast<std::uint32_t>(300));
    send(match, MessageId::SET_TARGET, {1, 1, packed, -1, 3});
    CHECK(worm.block.idle_ticks == 9);
    CHECK(worm.block.target_handle == 0);
    worm.block.has_turn = 1;
    send(match, MessageId::SET_TARGET, {1, 1, packed, -1, 3});
    CHECK(worm.block.idle_ticks == 0);
    CHECK(worm.block.target_x == Fixed::from_int(300).raw());
    CHECK(worm.block.target_y == Fixed::from_int(-20).raw());
    CHECK(worm.block.target_direction == -1);
    CHECK(worm.block.target_handle == 3);
}

TEST_CASE("the turn's messages reach the worm through its handler", "[worm]") {
    TestMatch match({1});
    send(match, MessageId::ACTIVATE);
    CHECK(match.worm(1, 1).block.active == 1u);
}

TEST_CASE("what the worm does not keep goes to what it owns", "[worm]") {
    TestMatch match({1});
    const ObjectId decor = match.state.objects.add(match.worm_id(1, 1), Decor{});
    send(match, MessageId::SET_WIND_TARGET, {0x20000});
    CHECK(match.state.objects.get<Decor>(decor).block.target_wind == Fixed::from_raw(0x20000));
}

// What the worm's drawings ease.

TEST_CASE("a worm's name tag starts whole and its aim display and icon at nothing", "[worm]") {
    const WormShown shown{};
    CHECK(shown.tag_fade == EasedValue{.value = 0x10000, .target = 0x10000});
    CHECK(shown.tag_grow == EasedValue{.value = 0x10000, .target = 0x10000});
    CHECK(shown.aim_fade == EasedValue{});
    CHECK(shown.aim_grow == EasedValue{});
    CHECK(shown.icon_pop == EasedValue{});
    CHECK(shown.icon_weapon == Weapon::NONE);
}

TEST_CASE("a key that counts fades the worm's aim display and name tag", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    show_all(worm.shown, 0x8000);
    send(match, MessageId::WALK_LEFT);
    CHECK(worm.shown.aim_fade == EasedValue{.value = 0x8000, .target = 0});
    CHECK(worm.shown.aim_grow == EasedValue{.value = 0x8000, .target = 0});
    CHECK(worm.shown.tag_fade == EasedValue{.value = 0x8000, .target = 0});
    CHECK(worm.shown.tag_grow == EasedValue{.value = 0x8000, .target = 0});
    // One that does not count leaves them.
    show_all(worm.shown, 0x8000);
    send(match, MessageId::AIM_UP);
    CHECK(worm.shown.aim_fade.target == 0x8000);
    // Nor does an announced weapon chosen outside the worm's turn.
    worm.block.has_turn = 0;
    worm.block.idle_ticks = 5;
    send(match, MessageId::SELECT_WEAPON, {1, 1, 0, 1});
    CHECK(worm.block.idle_ticks == 5);
    CHECK(worm.shown.tag_fade.target == 0x8000);
    // In its turn it counts.
    worm.block.has_turn = 1;
    send(match, MessageId::SELECT_WEAPON, {1, 1, 0, 1});
    CHECK(worm.block.idle_ticks == 0);
    CHECK(worm.shown.tag_fade.target == 0);
}

TEST_CASE("the Select Worm used shows the worm's aim display and name tag whole", "[worm]") {
    struct Case {
        std::int32_t team;
        std::int32_t worm;
        std::int32_t weapon;
        InPlaceType type;
        bool whole;
    };

    for (const Case test :
         {Case{1, 1, 5, InPlaceType::SELECT_WORM, true}, Case{2, 1, 5, InPlaceType::SELECT_WORM, false},
          Case{1, 2, 5, InPlaceType::SELECT_WORM, false}, Case{1, 1, 5, InPlaceType::TELEPORT, false},
          Case{1, 1, -1, InPlaceType::SELECT_WORM, false},
          Case{1, 1, static_cast<std::int32_t>(WEAPON_COUNT), InPlaceType::SELECT_WORM, false}}) {
        CAPTURE(test.team, test.worm, test.weapon, test.type);
        TestMatch match({1});
        WeaponDef& weapon = match.state.setup.weapons[5];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(test.type);
        send(match, MessageId::WEAPON_USED, {test.team, test.worm, 1, 1, 0, 0, 0, test.weapon});
        CHECK((match.worm(1, 1).shown.aim_fade.value == 0x10000) == test.whole);
    }

    // Another aim style is no Select Worm.
    TestMatch aimed({1});
    aimed.state.setup.weapons[5].aim_style = AimStyle::AIMED;
    aimed.state.setup.weapons[5].type = std::to_underlying(InPlaceType::SELECT_WORM);
    send(aimed, MessageId::WEAPON_USED, {1, 1, 1, 1, 0, 0, 0, 5});
    CHECK(aimed.worm(1, 1).shown.aim_fade.value == 0);
}

TEST_CASE("a worm's turn shows its aim display and name tag whole; its end fades the aim display", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    send(match, MessageId::TURN_STARTS);
    CHECK(worm.shown.aim_fade == EasedValue{.value = 0x10000, .target = 0x10000});
    // Each value and target written counts, the icon's not.
    CHECK(worm.shown.value_writes == std::array<std::uint32_t, SHOWN_VALUE_COUNT>{1, 1, 1, 1, 0});
    CHECK(worm.shown.target_writes == std::array<std::uint32_t, SHOWN_VALUE_COUNT>{1, 1, 1, 1, 0});
    CHECK(worm.shown.aim_grow == EasedValue{.value = 0x10000, .target = 0x10000});
    show_all(worm.shown, 0x4000);
    send(match, MessageId::TURN_ENDS);
    CHECK(worm.shown.aim_fade == EasedValue{.value = 0x4000, .target = 0});
    CHECK(worm.shown.aim_grow == EasedValue{.value = 0x4000, .target = 0});
    CHECK(worm.shown.tag_fade == EasedValue{.value = 0x4000, .target = 0x10000});
    CHECK(worm.shown.tag_grow == EasedValue{.value = 0x4000, .target = 0x10000});
}

TEST_CASE("the weapon in hand shows its icon over a worm on a rope or a jet pack, or aiming one used in place",
          "[worm]") {
    struct Case {
        WormState state;
        AimStyle aim_style;
        InPlaceType type;
        std::int32_t pop;
    };

    const std::array cases{
        Case{WormState::NINJA_ROPE, AimStyle::AIMED, InPlaceType{}, 1},
        Case{WormState::BUNGEE, AimStyle::AIMED, InPlaceType{}, 1},
        Case{WormState::JET_PACK, AimStyle::AIMED, InPlaceType{}, 2},
        Case{WormState::PARACHUTE, AimStyle::AIMED, InPlaceType{}, 2},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::SUICIDE_BOMBER, 1},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::UTILITY, 1},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::EARTH_QUAKE, 1},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::SCALES, 1},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::JET_PACK, 1},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::ARMAGEDDON, 1},
        Case{WormState::AIMING, AimStyle::IN_PLACE, InPlaceType::TELEPORT, 0},
        Case{WormState::AIMING, AimStyle::AIMED, InPlaceType::UTILITY, 0},
        Case{WormState::IDLE, AimStyle::IN_PLACE, InPlaceType::UTILITY, 0},
    };

    for (const Case& test : cases) {
        CAPTURE(test.state, test.aim_style, test.type);
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        WeaponDef& weapon = match.state.setup.weapons[5];
        weapon.aim_style = test.aim_style;
        weapon.type = std::to_underlying(test.type);
        worm.block.weapon = 5;
        worm.entity.block.state = std::to_underlying(test.state);
        worm.shown.icon_pop = {.value = 0x3000, .target = 0x3000};
        show_weapon_icon(worm, match.state);
        CHECK(worm.shown.icon_weapon == (test.pop != 0 ? Weapon::SHEEP_LAUNCHER : Weapon::NONE));
        CHECK(worm.shown.icon_pop == EasedValue{.value = 0, .target = test.pop << 16});
    }
}

TEST_CASE("the same icon keeps popping; nothing in hand shows none", "[worm]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
    worm.block.weapon = 5;
    worm.shown.icon_weapon = Weapon::SHEEP_LAUNCHER;
    worm.shown.icon_pop = {.value = 0x3000, .target = 0};
    show_weapon_icon(worm, match.state);
    CHECK(worm.shown.icon_pop == EasedValue{.value = 0x3000, .target = 0x10000});
    // Only the target was written.
    CHECK(worm.shown.value_writes[static_cast<std::size_t>(ShownValue::ICON_POP)] == 0U);
    // A kind past the table reads kind 0's definition.
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    worm.block.weapon = WEAPON_COUNT;
    show_weapon_icon(worm, match.state);
    CHECK(worm.shown.icon_weapon == Weapon::NONE);
    worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
    worm.block.weapon = 0;
    show_weapon_icon(worm, match.state);
    CHECK(worm.shown.icon_weapon == Weapon::NONE);
    CHECK(worm.shown.icon_pop == EasedValue{});
    // Nothing in hand writes the icon's value every frame.
    CHECK(worm.shown.value_writes[static_cast<std::size_t>(ShownValue::ICON_POP)] == 2U);
}

TEST_CASE("the frame shows the weapon's icon", "[worm]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.setup.weapons[5].aim_style = AimStyle::IN_PLACE;
    match.state.setup.weapons[5].type = std::to_underlying(InPlaceType::UTILITY);
    worm.block.weapon = 5;
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    send(match, MessageId::FRAME);
    CHECK(worm.shown.icon_weapon == Weapon::SHEEP_LAUNCHER);
}