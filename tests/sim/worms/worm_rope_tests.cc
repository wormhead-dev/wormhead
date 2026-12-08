// SPDX-License-Identifier: GPL-3.0-or-later
// The Ninja Rope (worm_rope.cc): the throw, state SHOOTING_ROPE's entry, the rope's
// flight and hold, state NINJA_ROPE's entry and frame, the keys on it, and the fire
// key in the air and while hanging.
#include <manager/lines.hh>
#include <weapons/weapon_settings.hh>
#include <world/entities.hh>
#include <world/line.hh>
#include <worms/worm.hh>
#include <worms/worm_rope.hh>

#include <wh/sim/events/line_queued.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_used.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::px;

namespace {

constexpr auto ROPE = static_cast<std::size_t>(Weapon::NINJA_ROPE);

void play_sprites_at_once(MatchState& state) {
    for (auto& timing : state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }
}

// The rope's options: the ropes a turn (byte 0), its length (byte 1, in
// 5/21 px) and its swing setting (byte 2).
void rope_options(MatchState& state, std::int8_t ropes, std::uint8_t length, std::int8_t swing = 0) {
    state.setup.weapons[ROPE].options =
        static_cast<std::int32_t>(static_cast<std::uint8_t>(ropes) | (static_cast<std::uint32_t>(length) << 8) |
                                  (static_cast<std::uint32_t>(static_cast<std::uint8_t>(swing)) << 16));
}

// Worm 1 a pixel at (32, 40) of an empty landscape, its turn running, the
// rope in hand: one rope a turn, 100 lengths (420 px).
TestWorld roper(std::int32_t version = 400) {
    TestWorld match;
    match.state.settings.logic_version = version;
    play_sprites_at_once(match.state);
    rope_options(match.state, 1, 100);
    WeaponDef& weapon = match.state.setup.weapons[ROPE];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::NINJA_ROPE);
    match.place_worm(1, 1, 32, 40);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon = ROPE;
    block.active = 1;
    block.has_turn = 1;
    return match;
}

template <typename F>
void as_worm(TestWorld& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

void run(TestWorld& match, void (*work)(Worm&, MatchDelivery&)) {
    as_worm(match, [&](Worm& worm, MatchDelivery& delivery) { work(worm, delivery); });
}

void enter(TestWorld& match, WormState state) {
    as_worm(match, [&](Worm& worm, MatchDelivery& delivery) { set_state(worm, state, delivery); });
}

// The rope flying from worm 1 at `angle` (0 straight down).
void flying(TestWorld& match, std::int32_t angle) {
    WormBlock& block = match.worm(1, 1).block;
    block.rope_flying = 1;
    block.rope_angle = angle;
    block.rope_max_reach = 420;
}

// Worm 1 hangs on a line 30 px below (32, 10).
bool attach_line_for_test(TestWorld& match) {
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
    return attach_line(match.state, worm.entity, px(32).raw(), px(10).raw(), px(30).raw(), 0x8000);
}

// A weapon in worm 1's hand, in place of the rope.
WeaponDef& hold(TestWorld& match, AimStyle aim_style, std::int32_t type = 0, std::int32_t options = 0) {
    WeaponDef& weapon = match.state.setup.weapons[5];
    weapon.aim_style = aim_style;
    weapon.type = type;
    weapon.options = options;
    match.worm(1, 1).block.weapon = 5;
    return weapon;
}

void fire_key_in(TestWorld& match, WormState state) {
    match.worm(1, 1).entity.block.state = std::to_underlying(state);
    match.deliver(match.worm_id(1, 1), Message{.id = MessageId::FIRE});
}

}  // namespace

// ---- the throw ----

TEST_CASE("the turn's first throw counts its ropes; every throw takes the rope's reach and angle", "[rope]") {
    for (const auto& [ropes, left] : {std::pair{3, 4}, std::pair{-1, -1}}) {
        CAPTURE(ropes);
        TestWorld match = roper();
        rope_options(match.state, static_cast<std::int8_t>(ropes), 50);
        WormBlock& block = match.worm(1, 1).block;
        block.rope_reach = 9;
        block.rope_reach_fixed = 9;
        as_worm(match, [](Worm& worm, MatchDelivery& delivery) { throw_rope(worm, 0x1234, delivery); });
        CHECK(block.ropes_left == left);
        CHECK(block.rope_max_reach == 210);
        CHECK(block.rope_angle == 0x1234);
        CHECK(block.rope_reach == 0);
        CHECK(block.rope_reach_fixed == 0);
        CHECK(block.rope_flying == 1);
        CHECK(match.state.transient.sync.ready == 1u);
    }

    // A later throw keeps the count; a kept snapshot keeps the sync point.
    TestWorld later = roper();
    WormBlock& block = later.worm(1, 1).block;
    block.rope_used = 1;
    block.ropes_left = 2;
    later.state.transient.sync.snapshot_taken = 1;
    as_worm(later, [](Worm& worm, MatchDelivery& delivery) { throw_rope(worm, 0, delivery); });
    CHECK(block.ropes_left == 2);
    CHECK(later.state.transient.sync.ready == 0u);
    // Nor while an instant replay plays.
    TestWorld replay = roper();
    replay.state.transient.sync.replaying = 1;
    as_worm(replay, [](Worm& worm, MatchDelivery& delivery) { throw_rope(worm, 0, delivery); });
    CHECK(replay.state.transient.sync.ready == 0u);
}

TEST_CASE("state SHOOTING_ROPE throws the rope along the aim, within the swing setting's limits", "[rope]") {
    struct Case {
        bool unlimited;
        std::int32_t facing;
        std::int32_t aim;
        std::int32_t angle;  // the throw's
    };

    for (const Case test : {Case{false, 1, 0x1000, 13107 / 2}, Case{true, 1, 0x1000, 0x800},
                            Case{false, -1, 0x9000, (0x20000 - 0x9000) / 2}}) {
        CAPTURE(test.unlimited, test.facing, test.aim);
        TestWorld match = roper();
        match.state.settings.rope_aim_unlimited = test.unlimited;
        Worm& worm = match.worm(1, 1);
        worm.block.facing = test.facing;
        worm.block.aim_angle = test.aim;
        worm.block.aim_shown = 5;
        enter(match, WormState::SHOOTING_ROPE);
        CHECK(state_of(worm) == WormState::SHOOTING_ROPE);
        CHECK(worm.block.rope_angle == test.angle);
        CHECK(worm.block.rope_flying == 1);
        CHECK(worm.block.aim_shown == 0u);
        CHECK(worm.animation.glyph == 540);
    }
}

// ---- the flight ----

TEST_CASE("the rope reaches 20 pixels further each frame and falls at its reach", "[rope]") {
    TestWorld match = roper();
    flying(match, 0x8000);  // straight up, into nothing
    WormBlock& block = match.worm(1, 1).block;
    block.rope_max_reach = 41;
    run(match, fly_rope);
    CHECK(block.rope_reach == 20);
    CHECK(block.rope_flying == 1);
    run(match, fly_rope);
    CHECK(block.rope_reach == 40);
    run(match, fly_rope);
    CHECK(block.rope_flying == 0);
    // Not flying, nothing moves.
    run(match, fly_rope);
    CHECK(block.rope_reach == 60);
}

TEST_CASE("the rope flies on in the air and while thrown; elsewhere only with the turn, falling slowly or tumbling",
          "[rope]") {
    struct Case {
        WormState state;
        std::int32_t version;
        std::uint32_t has_turn;
        std::uint32_t turn_ending;
        std::int32_t speed_y;
        bool flies;
    };

    for (const Case test :
         {Case{WormState::SHOOTING_ROPE, 400, 0, 0, 0, true}, Case{WormState::KNOCKED, 400, 0, 0, 0, true},
          Case{WormState::JUMP_WIND_UP, 400, 0, 0, 0, true}, Case{WormState::JUMPING, 400, 0, 0, 0, true},
          Case{WormState::LANDING, 400, 0, 0, 0, true}, Case{WormState::FALLING, 400, 0, 0, 0, true},
          Case{WormState::STUCK, 484, 0, 0, 0, true}, Case{WormState::STUCK, 483, 1, 0, 0, false},
          Case{WormState::IDLE, 151, 0, 0, 0, true}, Case{WormState::IDLE_BLOCKED, 150, 1, 0, 0, false},
          Case{WormState::TUMBLING_NEW, 400, 1, 0, 0, true}, Case{WormState::TUMBLING_NEW, 400, 0, 0, 0, false},
          Case{WormState::TUMBLING_NEW, 400, 1, 1, 0, false}, Case{WormState::SLIDING, 76, 1, 0, 0x7FFFF, true},
          Case{WormState::SLIDING, 76, 1, 0, -0x80000, false}}) {
        CAPTURE(test.state, test.version, test.has_turn, test.turn_ending, test.speed_y);
        TestWorld match = roper(test.version);
        flying(match, 0x8000);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(test.state);
        worm.block.has_turn = test.has_turn;
        worm.block.turn_ending = test.turn_ending;
        worm.entity.block.speed_y = Fixed::from_raw(test.speed_y);
        run(match, fly_rope);
        CHECK(worm.block.rope_flying == (test.flies ? 1 : 0));
    }
}

TEST_CASE("caught 10 pixels away or more, the worm hangs on the rope; the turn's first rope is its shot", "[rope]") {
    TestWorld match = roper();
    match.solid(0, 10, 64, 11);
    flying(match, 0x8000);
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.ropes_left = 2;
    block.shots = 0;
    block.shot_limit = 1;
    match.record(1, 1).turn_running = 1;
    run(match, fly_rope);  // 20 px: not yet
    REQUIRE(block.rope_flying == 1);
    run(match, fly_rope);  // 40 px: the ceiling, 30 px up
    CHECK(block.rope_flying == 0);
    CHECK(state_of(worm) == WormState::NINJA_ROPE);
    CHECK(worm.entity.block.projectile_physics == 1);
    CHECK(worm.entity.block.arc_a == px(32));
    CHECK(worm.entity.block.arc_b == px(10));
    CHECK(worm.entity.block.arc_phase == px(30).raw());
    CHECK(block.ropes_left == 1);
    // The shot counted, then the weapon put away (message WEAPON_PUT_AWAY).
    CHECK(block.shots == 0);
    CHECK(block.weapon == 0u);
    CHECK(block.rope_used == 1);
    CHECK(match.record(1, 1).use_counts[0] == 1u);
    CHECK(match.events.told<WeaponUsed>().size() == 1u);
    CHECK(match.events.told<WeaponPutAway>().size() == 1u);

    // Off the rope and thrown again: the rope holds, but is no shot.
    enter(match, WormState::KNOCKED);
    flying(match, 0x8000);
    run(match, fly_rope);
    run(match, fly_rope);
    CHECK(state_of(worm) == WormState::NINJA_ROPE);
    CHECK(block.ropes_left == 0);
    CHECK(match.events.told<WeaponUsed>().size() == 1u);
}

TEST_CASE("before rules 35 the rope holds from the first pixel round the worm 10 pixels from where it caught",
          "[rope]") {
    TestWorld match = roper(34);
    match.solid(0, 30, 64, 31);
    flying(match, 0x8000);
    run(match, fly_rope);
    Worm& worm = match.worm(1, 1);
    CHECK(worm.block.rope_flying == 0);
    CHECK(state_of(worm) == WormState::NINJA_ROPE);
    CHECK(worm.entity.block.arc_a == px(32));
    CHECK(worm.entity.block.arc_b == px(30));
    CHECK(worm.entity.block.arc_phase == px(10).raw());
    CHECK(worm.entity.block.x.whole() == 31);
    CHECK(worm.entity.block.y.whole() == 39);
    // Five pixels up nothing round the worm is far enough.
    TestWorld near = roper(34);
    near.solid(0, 35, 64, 36);
    flying(near, 0x8000);
    run(near, fly_rope);
    CHECK(state_of(near.worm(1, 1)) == WormState::IDLE);
    CHECK(near.worm(1, 1).entity.block.x == px(32));
    CHECK(near.worm(1, 1).entity.block.y == px(40));
    CHECK(near.state.unported.parts.empty());
}

TEST_CASE("caught too near or too far for the line, the rope does not hold", "[rope]") {
    // Five pixels up.
    TestWorld near = roper();
    near.solid(0, 35, 64, 36);
    flying(near, 0x8000);
    run(near, fly_rope);
    CHECK(near.worm(1, 1).block.rope_flying == 0);
    CHECK(state_of(near.worm(1, 1)) == WormState::IDLE);

    // 530 pixels down: more than the line's 64 steps.
    TestWorld deep = roper();
    deep.state.landscape.mask = testing::empty_mask(64, 600);
    testing::fill(deep.state.landscape.mask, 0, 570, 64, 571);
    flying(deep, 0);
    WormBlock& block = deep.worm(1, 1).block;
    block.rope_max_reach = 1000;
    block.rope_reach_fixed = px(540).raw();
    run(deep, fly_rope);
    CHECK(block.rope_flying == 0);
    CHECK(state_of(deep.worm(1, 1)) == WormState::IDLE);
}

TEST_CASE("before rules 107 the rope flies from the worm's whole pixel", "[rope]") {
    TestWorld match = roper(106);
    match.solid(0, 10, 64, 11);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.x = Fixed::from_raw(px(32).raw() + 0x8000);
    worm.entity.block.state = std::to_underlying(WormState::JUMPING);
    flying(match, 0x8000);
    worm.block.rope_reach_fixed = px(20).raw();
    run(match, fly_rope);
    // The anchor keeps the worm's own fraction.
    CHECK(worm.entity.block.arc_a == Fixed::from_raw(px(32).raw() + 0x8000));
}

// ---- on the rope ----

TEST_CASE("on the rope the worm says how many ropes it has left, when the scheme counts them", "[rope]") {
    struct Case {
        std::int8_t ropes;  // the scheme's
        std::int32_t left;
        std::uint8_t plural;
        bool says;
        bool clears;
    };

    for (const Case test : {Case{0, 0, 0, false, false}, Case{3, 0, 0, true, true}, Case{3, 1, 1, true, true},
                            Case{3, 2, 0, true, true}, Case{3, 2, 1, true, false}}) {
        CAPTURE(test.ropes, test.left, test.plural);
        TestWorld match = roper();
        rope_options(match.state, test.ropes, 100);
        match.state.setup.plural_speech = test.plural;
        match.worm(1, 1).block.ropes_left = test.left;
        enter(match, WormState::NINJA_ROPE);
        CHECK(match.worm(1, 1).animation.glyph == 147);
        const auto lines = match.events.told<LineQueued>();
        REQUIRE(lines.size() == (test.says ? 1u : 0u));

        if (test.says) {
            CHECK((lines.front().line.clear != 0) == test.clears);
            CHECK(lines.front().text == count_left_text(test.left, test.plural != 0));
        }
    }
}

TEST_CASE("on the rope the worm leans with the line; under the plain rules it lets go once its turn is over",
          "[rope]") {
    struct Case {
        std::uint8_t rules;
        std::uint32_t has_turn;
        std::uint32_t turn_ending;
        bool lets_go;
    };

    for (const Case test : {Case{0, 1, 0, false}, Case{0, 0, 0, true}, Case{0, 1, 1, true}, Case{1, 0, 0, false}}) {
        CAPTURE(test.rules, test.has_turn, test.turn_ending);
        TestWorld match = roper();
        match.state.setup.control_rules = test.rules;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
        worm.entity.block.angle = 0x1000;
        worm.entity.block.boost_angle = 7;
        worm.block.facing = -1;
        worm.block.has_turn = test.has_turn;
        worm.block.turn_ending = test.turn_ending;
        worm.animation = {};
        worm.animation.divisor = 1;
        run(match, tick_rope);
        CHECK(worm.entity.block.boost_angle == 15073);
        CHECK(state_of(worm) == (test.lets_go ? WormState::IDLE : WormState::NINJA_ROPE));

        if (!test.lets_go) {
            CHECK(worm.animation.value == 0x1000 - 0xBE00);
        }
    }
}

TEST_CASE("on the rope the walking keys push the worm; up winds the rope in and down lets it out", "[rope]") {
    TestWorld match = roper();
    match.solid(32, 10, 33, 11);
    Worm& worm = match.worm(1, 1);
    REQUIRE(attach_line_for_test(match));
    WormBlock& block = worm.block;
    block.rope_max_reach = 420;
    block.right_held = 1;
    run(match, rope_keys);
    CHECK(block.thrusting == 1);
    CHECK(worm.entity.block.speed_x == Fixed::from_raw(0x1999));
    CHECK(worm.entity.block.speed_y == Fixed::from_raw(0x1999));

    block.right_held = 0;
    block.up_held = 1;
    run(match, rope_keys);
    CHECK(block.thrusting == 0);
    CHECK(worm.entity.block.arc_phase == px(26).raw());

    block.up_held = 0;
    block.down_held = 1;
    run(match, rope_keys);
    CHECK(worm.entity.block.arc_phase == px(30).raw());
    // Not past the rope's reach.
    block.rope_max_reach = 30;
    run(match, rope_keys);
    CHECK(worm.entity.block.arc_phase == px(30).raw());
}

// ---- the fire key in the air and while hanging ----

TEST_CASE("the fire key in the air throws the rope in hand, once a turn unless the scheme allows more", "[rope]") {
    struct Case {
        std::int32_t version;
        bool super_weapons;
        std::int32_t used;
        std::int32_t already_flying;
        bool throws;
    };

    for (const Case test : {Case{400, false, 0, 0, true}, Case{400, false, 1, 0, false}, Case{48, true, 1, 0, false},
                            Case{49, true, 1, 0, true}, Case{400, false, 0, 1, false}}) {
        CAPTURE(test.version, test.super_weapons, test.used, test.already_flying);
        TestWorld match = roper(test.version);
        match.state.settings.super_weapons = test.super_weapons ? SuperWeapons::ON : SuperWeapons::OFF;
        WormBlock& block = match.worm(1, 1).block;
        block.rope_used = test.used;
        block.rope_flying = test.already_flying;
        block.aim_angle = 0x1000;
        fire_key_in(match, WormState::JUMPING);
        CHECK((block.rope_flying == 1) == (test.throws || test.already_flying == 1));

        if (test.throws) {
            // The aim within the swing setting's limits, and the turn ready.
            CHECK(block.aim_angle == 13107);
            CHECK(match.state.transient.sync.ready == 1u);
        }
    }

    TestWorld unlimited = roper();
    unlimited.state.settings.rope_aim_unlimited = true;
    unlimited.worm(1, 1).block.aim_angle = 0x1000;
    fire_key_in(unlimited, WormState::FALLING);
    CHECK(unlimited.worm(1, 1).block.aim_angle == 0x1000);
    CHECK(unlimited.worm(1, 1).block.rope_angle == 0x800);
}

TEST_CASE("the fire key in the air: placed weapons and some in-place weapons are used at once", "[rope]") {
    TestWorld none = roper();
    none.worm(1, 1).block.weapon = 0;
    fire_key_in(none, WormState::JUMPING);
    CHECK(none.state.unported.parts.empty());
    TestWorld inactive = roper();
    inactive.worm(1, 1).block.active = 0;
    fire_key_in(inactive, WormState::JUMPING);
    CHECK(inactive.worm(1, 1).block.rope_flying == 0);

    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        bool used;
    };

    for (const Case& test :
         {Case{AimStyle::PLACED, 1, true}, Case{AimStyle::IN_PLACE, 1, true}, Case{AimStyle::IN_PLACE, 3, true},
          Case{AimStyle::IN_PLACE, 4, true}, Case{AimStyle::IN_PLACE, 8, true}, Case{AimStyle::IN_PLACE, 19, true},
          Case{AimStyle::IN_PLACE, 2, false}, Case{AimStyle::TARGETED, 0, false}}) {
        CAPTURE(test.aim_style, test.type);
        TestWorld match = roper();
        hold(match, test.aim_style, test.type);
        fire_key_in(match, WormState::LANDING);
        CHECK(match.state.transient.sync.ready == (test.used ? 1U : 0U));
        CHECK(match.state.transient.sync.ready == (test.used ? 1U : 0U));
    }
}

TEST_CASE("the fire key while hanging: nothing in hand, a target asked for, the Teleport's place and the Girder",
          "[rope]") {
    // Nothing in hand: before rules 43 the match's status is set.
    for (const auto& [version, status] :
         {std::pair{42, GameState::FAULT}, std::pair{43, GameState::PLAYING}, std::pair{1, GameState::PLAYING}}) {
        CAPTURE(version);
        TestWorld match = roper(version);
        match.worm(1, 1).block.weapon = 0;
        fire_key_in(match, WormState::NINJA_ROPE);
        CHECK(match.state.data.random.game_state == status);
    }

    // From rules 378 a weapon that needs a target refuses without one;
    // from 385 only those, before it any weapon.
    struct Case {
        std::int32_t version;
        AimStyle aim_style;
        std::int32_t options;
        bool reported;
    };

    for (const Case test : {Case{384, AimStyle::AIMED, 3, false}, Case{385, AimStyle::AIMED, 3, true},
                            Case{377, AimStyle::AIMED, 3, true}, Case{385, AimStyle::TARGETED, 0, false},
                            Case{385, AimStyle::PLACED, 2, true}}) {
        CAPTURE(test.version, test.aim_style, test.options);
        TestWorld match = roper(test.version);
        hold(match, test.aim_style, 0, test.options);
        fire_key_in(match, WormState::NINJA_ROPE);
        CHECK((match.state.transient.sync.ready != 0) == test.reported);
    }

    // The Teleport's place is asked for and moved to its pixel; nowhere
    // refuses. Then the Teleport is used from the rope.
    for (const std::int32_t target_y : {Fixed::from_raw(0x148000).raw(), px(70).raw()}) {
        CAPTURE(target_y);
        TestWorld match = roper();
        match.state.data.frame.lowest_spawn_y = 60;
        hold(match, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::TELEPORT));
        WormBlock& block = match.worm(1, 1).block;
        block.target_direction = 1;
        block.target_x = px(10).raw();
        block.target_y = target_y;
        fire_key_in(match, WormState::NINJA_ROPE);
        CHECK(block.target_y == (target_y < px(60).raw() ? px(20).raw() : target_y));
        CHECK(match.state.transient.sync.ready == (target_y < px(60).raw() ? 1U : 0U));
    }

    // A girder must fit, unless from rules 33 it has no handle.
    for (const std::int32_t handle : {0, 1}) {
        CAPTURE(handle);
        TestWorld girder = roper();
        hold(girder, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
        girder.worm(1, 1).block.target_direction = 1;
        girder.worm(1, 1).block.target_handle = handle;
        fire_key_in(girder, WormState::NINJA_ROPE);
        // The match has no girder pictures: one with a handle does not fit.
        CHECK(noted(girder.state, "a target image the game data did not give") == (handle != 0));
        CHECK(girder.state.transient.sync.ready == (handle == 0 ? 1U : 0U));
    }

    // Below rules 33 even a girder without a handle must fit; one that fits
    // is used.
    struct GirderCase {
        std::int32_t version;
        std::int32_t handle;
        bool image;
        bool used;
    };

    for (const GirderCase& test : {GirderCase{32, 0, false, false}, GirderCase{400, 1, true, true}}) {
        CAPTURE(test.version, test.handle);
        TestWorld girder = roper(test.version);
        girder.state.setup.map_width = 64;
        girder.state.setup.map_height = 64;

        if (test.image) {
            girder.state.setup.target_images[1] = testing::solid_shape(1, 1).mask;
        }

        hold(girder, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
        WormBlock& block = girder.worm(1, 1).block;
        block.target_direction = 1;
        block.target_handle = test.handle;
        block.target_x = px(10).raw();
        block.target_y = px(10).raw();
        fire_key_in(girder, WormState::NINJA_ROPE);
        CHECK(girder.state.transient.sync.ready == (test.used ? 1U : 0U));
    }
}

TEST_CASE("what a weapon does from a rope, jet pack, bungee or parachute: used at once, or not at all", "[rope]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        std::int32_t options;
        std::uint8_t rules;
        bool used;
    };

    for (const Case& test : {Case{AimStyle::AIMED, 0, 3, 0, true}, Case{AimStyle::AIMED, 0, 4, 0, false},
                             Case{AimStyle::PLACED, 0, 1, 0, true}, Case{AimStyle::TARGETED, 0, 0, 0, true},
                             Case{AimStyle::IN_PLACE, 13, 0, 2, true}, Case{AimStyle::IN_PLACE, 14, 0, 1, false},
                             Case{AimStyle::IN_PLACE, 8, 0, 0, true}, Case{AimStyle::IN_PLACE, 6, 0, 0, false},
                             Case{AimStyle::NONE, 0, 0, 0, false}, Case{AimStyle::IN_PLACE, 15, 0, 2, true},
                             Case{AimStyle::IN_PLACE, 16, 0, 0, true}, Case{AimStyle::IN_PLACE, 19, 0, 0, true},
                             Case{AimStyle::IN_PLACE, 21, 0, 0, true}, Case{AimStyle::IN_PLACE, 22, 0, 0, true},
                             Case{AimStyle::IN_PLACE, 24, 0, 0, true}}) {
        CAPTURE(test.aim_style, test.type, test.options, test.rules);
        TestWorld match = roper();
        match.state.setup.control_rules = test.rules;
        hold(match, test.aim_style, test.type, test.options);
        match.worm(1, 1).block.target_direction = 1;
        fire_key_in(match, WormState::JET_PACK);
        CHECK(match.state.transient.sync.ready == (test.used ? 1U : 0U));
    }

    // Before rules 2 nothing is asked first: the Girder goes straight to the
    // weapon's use; an inactive worm does nothing.
    TestWorld girder = roper(1);
    hold(girder, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
    fire_key_in(girder, WormState::NINJA_ROPE);
    CHECK(girder.state.transient.sync.ready == 1U);
    TestWorld old = roper(1);
    hold(old, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
    old.worm(1, 1).block.active = 0;
    fire_key_in(old, WormState::NINJA_ROPE);
    CHECK(old.state.transient.sync.ready == 0U);
}

TEST_CASE("without a target from rules 385, the Teleport and the Girder refuse; other weapons do not", "[rope]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        std::int32_t options;
        bool used;  // whether it is then used from the rope
    };

    for (const Case& test : {Case{AimStyle::IN_PLACE, std::to_underlying(InPlaceType::TELEPORT), 0, false},
                             Case{AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER), 0, false},
                             Case{AimStyle::IN_PLACE, std::to_underlying(InPlaceType::UTILITY), 0, true},
                             Case{AimStyle::PLACED, 0, 1, true}, Case{AimStyle::NONE, 0, 0, false}}) {
        CAPTURE(test.aim_style, test.type, test.options);
        TestWorld match = roper(385);
        hold(match, test.aim_style, test.type, test.options);
        fire_key_in(match, WormState::NINJA_ROPE);
        CHECK(match.state.transient.sync.ready == (test.used ? 1U : 0U));
    }
}

TEST_CASE("a homing shot charged or dropped needs a target; others aimed or placed do not", "[rope]") {
    for (const auto& [aim_style, options] : {std::pair{AimStyle::AIMED, 3}, std::pair{AimStyle::PLACED, 2}}) {
        for (const Flight flight : {Flight::HOMING, Flight::BALLISTIC}) {
            CAPTURE(aim_style, flight);
            TestWorld match = roper(385);
            WeaponDef& weapon = hold(match, aim_style, 0, options);
            change_weapon_settings<LaunchSettings>(
                weapon, [&](LaunchSettings& launch) { launch.shots.first_shot.flight = flight; });
            fire_key_in(match, WormState::NINJA_ROPE);
            // Refused without a target; else used.
            CHECK((match.state.transient.sync.ready == 0) == (flight == Flight::HOMING));
        }
    }
}

TEST_CASE("the rope's shot is heard from the worm, its catch from where it caught", "[rope]") {
    TestWorld match = roper();
    as_worm(match, [](Worm& worm, MatchDelivery& delivery) { throw_rope(worm, 0, delivery); });
    auto queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::NINJA_ROPE_FIRE});
    CHECK(queued[0].priority == 3);
    CHECK(queued[0].source.object == match.worm_id(1, 1));

    match.events.events.clear();
    match.solid(0, 10, 64, 11);
    flying(match, 0x8000);
    run(match, fly_rope);
    CHECK(match.events.told<SoundQueued>().empty());
    run(match, fly_rope);
    queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::NINJA_ROPE_IMPACT});
    CHECK(queued[0].source.from == Heard::POINT);
    CHECK(queued[0].source.x == match.worm(1, 1).entity.block.arc_a);
    CHECK(queued[0].source.y == match.worm(1, 1).entity.block.arc_b);
}

TEST_CASE("a girder that does not fit while hanging beeps at the target", "[rope]") {
    for (const std::int32_t handle : {1, 0}) {
        CAPTURE(handle);
        TestWorld girder = roper();
        hold(girder, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
        WormBlock& block = girder.worm(1, 1).block;
        block.target_direction = 1;
        block.target_handle = handle;
        block.target_x = px(12).raw();
        block.target_y = px(14).raw();
        fire_key_in(girder, WormState::NINJA_ROPE);
        const auto started = girder.events.told<SoundStarted>();
        const auto beeps = std::ranges::count_if(started, [](const SoundStarted& sound) {
            return sound.sound == wh::ids::Sound{wh::ids::EffectSample::WARNING_BEEP};
        });
        // Without a handle (from rules 33) there is nothing to fit.
        REQUIRE(beeps == (handle != 0 ? 1 : 0));

        if (handle != 0) {
            CHECK(started[0].priority == 8);
            CHECK(started[0].slot == NO_SLOT);
            CHECK(started[0].source ==
                  SoundSource{.from = Heard::POINT, .x = px(12), .y = px(14), .object = NO_OBJECT});
        }
    }
}

// ---- the jump key while flung ----

namespace {

void jump_key_flung(TestWorld& match, std::uint8_t super_weapons) {
    match.state.settings.super_weapons = static_cast<SuperWeapons>(super_weapons);
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::KNOCKED);
    match.deliver(match.worm_id(1, 1), Message{.id = MessageId::JUMP});
}

// The warning beeps heard, and how many of them from the worm.
std::pair<std::ptrdiff_t, std::ptrdiff_t> beeps(TestWorld& match) {
    const auto started = match.events.told<SoundStarted>();
    const auto beep = [](const SoundStarted& sound) {
        return sound.sound == wh::ids::Sound{wh::ids::EffectSample::WARNING_BEEP};
    };
    const ObjectId worm = match.worm_id(1, 1);
    return {std::ranges::count_if(started, beep), std::ranges::count_if(started, [&](const SoundStarted& sound) {
                return beep(sound) && sound.source.object == worm;
            })};
}

}  // namespace

TEST_CASE("the jump key of a flung worm does nothing without super weapons", "[rope]") {
    TestWorld match = roper();
    hold(match, AimStyle::PLACED, 0, 1);
    jump_key_flung(match, 0);
    CHECK(match.state.transient.sync.ready == 0U);
    CHECK(beeps(match).first == 0);
}

TEST_CASE("under super weapons the jump key uses the flung worm's weapon as from a rope", "[rope]") {
    TestWorld match = roper();
    hold(match, AimStyle::PLACED, 0, 1);
    jump_key_flung(match, 1);
    CHECK(match.state.transient.sync.ready == 1U);
    CHECK(beeps(match).first == 0);
    // One it cannot use beeps at the worm.
    TestWorld none = roper();
    hold(none, AimStyle::NONE);
    jump_key_flung(none, 2);
    CHECK(beeps(none) == std::pair<std::ptrdiff_t, std::ptrdiff_t>{1, 1});
}

TEST_CASE("from rules 49 a flung worm's rope still flying refuses the jump key", "[rope]") {
    for (const auto& [version, used] : {std::pair{48, true}, std::pair{49, false}}) {
        CAPTURE(version);
        TestWorld match = roper(version);
        hold(match, AimStyle::PLACED, 0, 1);
        match.worm(1, 1).block.rope_flying = 1;
        jump_key_flung(match, 1);
        CHECK(match.state.transient.sync.ready == (used ? 1U : 0U));
        CHECK(beeps(match).second == (used ? 0 : 1));
    }
}

TEST_CASE("from rules 385 the flung worm's jump key asks for a weapon and its target", "[rope]") {
    // Nothing in hand: a beep from rules 462, before it the match's status.
    for (const auto& [version, status, beeped] :
         {std::tuple{400, GameState::FAULT, 0}, std::tuple{462, GameState::PLAYING, 1}}) {
        CAPTURE(version);
        TestWorld match = roper(version);
        match.worm(1, 1).block.weapon = 0;
        jump_key_flung(match, 1);
        CHECK(match.state.data.random.game_state == status);
        CHECK(beeps(match).second == beeped);
    }

    // A weapon that needs a target refuses without one, beeping there.
    TestWorld untargeted = roper();
    hold(untargeted, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::TELEPORT));
    jump_key_flung(untargeted, 1);
    CHECK(beeps(untargeted) == std::pair<std::ptrdiff_t, std::ptrdiff_t>{1, 0});

    // The Teleport's place is asked for and moved to its pixel; nowhere
    // refuses.
    for (const std::int32_t target_y : {Fixed::from_raw(0x148000).raw(), px(70).raw()}) {
        CAPTURE(target_y);
        TestWorld match = roper();
        match.state.data.frame.lowest_spawn_y = 60;
        hold(match, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::TELEPORT));
        WormBlock& block = match.worm(1, 1).block;
        block.target_direction = 1;
        block.target_x = px(10).raw();
        block.target_y = target_y;
        jump_key_flung(match, 1);
        CHECK(block.target_y == (target_y < px(60).raw() ? px(20).raw() : target_y));
        CHECK(match.state.transient.sync.ready == (target_y < px(60).raw() ? 1U : 0U));
    }

    // A girder with a handle must fit; one without needs no place.
    for (const std::int32_t handle : {0, 1}) {
        CAPTURE(handle);
        TestWorld girder = roper();
        hold(girder, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
        girder.worm(1, 1).block.target_direction = 1;
        girder.worm(1, 1).block.target_handle = handle;
        jump_key_flung(girder, 1);
        CHECK(girder.state.transient.sync.ready == (handle == 0 ? 1U : 0U));
        CHECK(beeps(girder).first == (handle == 0 ? 0 : 1));
    }

    // One with a handle that fits is used.
    TestWorld fits = roper();
    fits.state.setup.map_width = 64;
    fits.state.setup.map_height = 64;
    fits.state.setup.target_images[1] = testing::solid_shape(1, 1).mask;
    hold(fits, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::GIRDER));
    WormBlock& placed = fits.worm(1, 1).block;
    placed.target_direction = 1;
    placed.target_handle = 1;
    placed.target_x = px(10).raw();
    placed.target_y = px(10).raw();
    jump_key_flung(fits, 1);
    CHECK(fits.state.transient.sync.ready == 1U);
    CHECK(beeps(fits).first == 0);
    // Before rules 385 nothing is asked.
    TestWorld old = roper(384);
    old.worm(1, 1).block.weapon = 0;
    jump_key_flung(old, 1);
    CHECK(old.state.data.random.game_state == GameState::PLAYING);
    CHECK(beeps(old).second == 1);
}

TEST_CASE("from super weapons 2 the flung worm's jump key also uses a weapon as in the air", "[rope]") {
    TestWorld match = roper();
    jump_key_flung(match, 2);
    CHECK(match.worm(1, 1).block.rope_flying == 1);
    TestWorld level_one = roper();
    jump_key_flung(level_one, 1);
    CHECK(level_one.worm(1, 1).block.rope_flying == 0);
    CHECK(beeps(level_one).second == 1);

    // Rules 41 to 84 let the rope be thrown again after a weapon used so.
    for (const auto& [version, used] : {std::pair{40, 1}, std::pair{41, 0}, std::pair{84, 0}, std::pair{85, 1}}) {
        CAPTURE(version);
        TestWorld again = roper(version);
        hold(again, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::PARACHUTE));
        WormBlock& block = again.worm(1, 1).block;
        block.rope_used = 1;
        jump_key_flung(again, 2);
        CHECK(block.rope_used == used);
    }
}
