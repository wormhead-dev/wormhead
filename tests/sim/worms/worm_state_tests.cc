// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::time_sprites;

namespace {

// The state change on the first team's first worm, as the worm's own code calls it.
void enter(TestMatch& match, WormState state) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { set_state(worm, state, delivery); });
}

void drop(TestMatch& match) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { drop_weapon(worm, delivery); });
}

// Between the cases of a table: the worm stands, nothing playing.
void stand(Worm& worm) {
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.animation = {};
}

// The worm stopped in `glyph` while in `state`.
void playing(Worm& worm, WormState state, std::int32_t glyph) {
    worm.entity.block.state = std::to_underlying(state);
    worm.animation = {};
    worm.animation.glyph = glyph;
}

// The match generator's state after `draws` draws from 0 on frame 0.
std::uint32_t after_draws(int draws) {
    wh::math::MatchRandom random(0);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(0);
    }

    return random.state();
}

// The damage figure in the worm's health text, at +9.
std::string damage_figure(const WormBlock& block) {
    std::string figure;

    for (std::size_t index = 9; index < block.health_text.size() && block.health_text[index] != 0; ++index) {
        figure.push_back(static_cast<char>(block.health_text[index]));
    }

    return figure;
}

struct StateCase {
    WormState state;
    std::int32_t expected;
};

}  // namespace

TEST_CASE("a worm's record is its team's record of its slot", "[worm state]") {
    TestMatch match({1, 2});
    CHECK(&record_of(match.state, match.worm(2, 2)) == &match.record(2, 2));
    CHECK(&record_of(match.state, match.worm(1, 1)) == &match.record(1, 1));
}

TEST_CASE("a worm keeps its weapon out in states CHARGING to AXE, SETTLING, SUICIDE_BOMBER and FIRING_AGAIN",
          "[worm state]") {
    for (std::int32_t state = 90; state <= 150; ++state) {
        const bool expected = (state >= 104 && state <= 114) || state == 116 || state == 117 || state == 138;
        CAPTURE(state);
        CHECK(keeps_weapon_out(static_cast<WormState>(state)) == expected);
    }

    CHECK_FALSE(keeps_weapon_out(WormState{}));
    CHECK_FALSE(keeps_weapon_out(static_cast<WormState>(-104)));
}

TEST_CASE("entering a state stores it on the worm and in its record", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    enter(match, WormState::WALKING);
    CHECK(state_of(match.worm(1, 1)) == WormState::WALKING);
    CHECK(match.record(1, 1).control_state == WormState::WALKING);
}

TEST_CASE("each state moves the worm to its layer of the world", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    // Knocked, on the rope or the bungee 5; on the jet pack or jumping 4;
    // swimming 6; falling and the weapon states 3; the rest 2.
    const std::array cases{
        StateCase{WormState::KNOCKED, 5},
        StateCase{WormState::NINJA_ROPE, 5},
        StateCase{WormState::BUNGEE, 5},
        StateCase{WormState::JET_PACK, 4},
        StateCase{WormState::JUMPING, 4},
        StateCase{WormState::SWIMMING, 6},
        StateCase{WormState::FIRE_PUNCH, 3},
        StateCase{WormState::KAMIKAZE, 3},
        StateCase{WormState::PNEUMATIC_DRILL, 3},
        StateCase{WormState::BLOW_TORCH, 3},
        StateCase{WormState::SUICIDE_BOMBER, 3},
        StateCase{WormState::LANDING_HARD, 3},
        StateCase{WormState::FALLING, 3},
        StateCase{WormState::SLIDING, 3},
        StateCase{WormState::FLYING, 3},
        StateCase{WormState::TUMBLING, 3},
        StateCase{WormState::FALLEN, 3},
        StateCase{WormState::OFF_SIDE, 3},
        StateCase{WormState::DROWNING, 3},
        StateCase{WormState::TUMBLING_NEW, 3},
        StateCase{WormState::CHARGING, 3},
        StateCase{WormState::FIRING, 3},
        StateCase{WormState::RECOIL, 3},
        StateCase{WormState::BURST_PAUSE, 3},
        StateCase{WormState::TELEPORTING, 3},
        StateCase{WormState::SHOOTING_ROPE, 3},
        StateCase{WormState::AXE, 3},
        StateCase{WormState::SETTLING, 3},
        StateCase{WormState::FIRING_AGAIN, 3},
        StateCase{WormState::AWAITING_SPAWN, 2},
        StateCase{WormState::IDLE, 2},
        StateCase{WormState::WALKING, 2},
        StateCase{WormState::AIMING, 2},
        StateCase{WormState::JUMP_WIND_UP, 2},
        StateCase{WormState::LANDING, 2},
        StateCase{WormState::PARACHUTE, 2},
        StateCase{WormState::LANDED_DEAD, 2},
        StateCase{WormState::DEAD, 2},
        StateCase{WormState::STUCK, 2},
        StateCase{WormState::IDLE_BLOCKED, 2},
    };

    for (const StateCase& entry : cases) {
        stand(worm);
        enter(match, entry.state);
        CAPTURE(entry.state);
        CHECK(worm.entity.block.layer == static_cast<Layer>(entry.expected));
        const auto layer = static_cast<std::size_t>(entry.expected);
        CHECK(match.state.world.layers[layer].index_of(match.worm_id(1, 1)).has_value());
    }
}

TEST_CASE("falling, going off the side and drowning take the worm's control away", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    const std::array cases{StateCase{WormState::FALLEN, 1},   StateCase{WormState::OFF_SIDE, 1},
                           StateCase{WormState::DROWNING, 1}, StateCase{WormState::LANDED_DEAD, 0},
                           StateCase{WormState::DEAD, 0},     StateCase{WormState::IDLE, 0}};
    for (const StateCase& entry : cases) {
        stand(worm);
        worm.block.lost_control = 0;
        enter(match, entry.state);
        CAPTURE(entry.state);
        CHECK(worm.block.lost_control == static_cast<std::uint32_t>(entry.expected));
    }
}

TEST_CASE("a worm without its turn stops its crate scan unless it is in a jump or a fall", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state : {WormState::TELEPORTING, WormState::JUMP_WIND_UP, WormState::JUMPING,
                                  WormState::LANDING, WormState::FALLING}) {
        stand(worm);
        worm.block.pickup_scan_pending = 1;
        enter(match, state);
        CAPTURE(state);
        CHECK(worm.block.pickup_scan_pending == 1u);
    }

    for (const WormState state : {WormState::IDLE, WormState::KNOCKED, WormState::FALLEN}) {
        stand(worm);
        worm.block.pickup_scan_pending = 1;
        enter(match, state);
        CAPTURE(state);
        CHECK(worm.block.pickup_scan_pending == 0u);
    }

    // With its turn the scan goes on.
    stand(worm);
    worm.block.has_turn = 1;
    worm.block.pickup_scan_pending = 1;
    enter(match, WormState::KNOCKED);
    CHECK(worm.block.pickup_scan_pending == 1u);
}

TEST_CASE("only a hard landing keeps its mark", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.block.hard_landing = 1;
    enter(match, WormState::FALLING);
    CHECK(worm.block.hard_landing == 0);
    stand(worm);
    worm.block.hard_landing = 1;
    enter(match, WormState::LANDING_HARD);
    CHECK(worm.block.hard_landing == 1);
}

TEST_CASE("standing again clears the fall and plays the idle version of the animation", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state : {WormState::IDLE, WormState::STUCK, WormState::IDLE_BLOCKED}) {
        playing(worm, WormState::FALLING, 478);
        worm.block.knocked_into_flight = 1;
        worm.block.max_impact_x = 5;
        worm.block.max_impact_y = 6;
        worm.block.fall_damage = 3;
        enter(match, state);
        CAPTURE(state);
        CHECK(state_of(worm) == state);
        CHECK(worm.block.knocked_into_flight == 0u);
        CHECK(worm.block.max_impact_x == 0);
        CHECK(worm.block.max_impact_y == 0);
        CHECK(worm.block.fall_damage == 0u);
        // 478's idle version (the table).
        CHECK(worm.animation.glyph == 0x8001DB);
    }
}

TEST_CASE("a worm getting up from state IDLE_BLOCKED keeps its animation and the fall's marks", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    playing(worm, WormState::IDLE_BLOCKED, 478);
    worm.block.knocked_into_flight = 1;
    worm.block.max_impact_y = 6;
    worm.block.fall_damage = 3;
    enter(match, WormState::IDLE);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.knocked_into_flight == 1u);
    CHECK(worm.block.max_impact_y == 6);
    CHECK(worm.block.fall_damage == 3u);
    CHECK(worm.animation.glyph == 478);
}

TEST_CASE("a beaten team's worm keeps its beaten animations", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.data.teams.teams[0].eliminated = 1;

    for (const std::int32_t glyph : {242, 448}) {
        playing(worm, WormState::FALLING, glyph);
        worm.block.fall_damage = 3;
        enter(match, WormState::IDLE);
        CAPTURE(glyph);
        CHECK(worm.animation.glyph == glyph);
        // The fall is cleared all the same.
        CHECK(worm.block.fall_damage == 0u);
    }

    playing(worm, WormState::FALLING, 478);
    enter(match, WormState::IDLE);
    CHECK(worm.animation.glyph == 0x8001DB);
    // A team still playing has 242 replaced.
    match.state.data.teams.teams[0].eliminated = 0;
    playing(worm, WormState::FALLING, 242);
    enter(match, WormState::IDLE);
    CHECK(worm.animation.glyph == 0x8001C0);
}

TEST_CASE("a passive team's worm keeps its team's sprites", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    // Its voice 18 gives it sprites 263 (18 + 245) and 469 (18 + 451), both
    // with idle versions of their own.
    match.state.settings.roster[0].speech_bank = 18;
    match.state.settings.roster[0].passive = 1;

    for (const std::int32_t glyph : {263, 469}) {
        playing(worm, WormState::FALLING, glyph);
        enter(match, WormState::IDLE);
        CAPTURE(glyph);
        CHECK(worm.animation.glyph == glyph);
    }

    playing(worm, WormState::FALLING, 478);
    enter(match, WormState::IDLE);
    CHECK(worm.animation.glyph == 0x8001DB);
    match.state.settings.roster[0].passive = 0;
    playing(worm, WormState::FALLING, 263);
    enter(match, WormState::IDLE);
    CHECK(worm.animation.glyph == 0x800187);
    playing(worm, WormState::FALLING, 469);
    enter(match, WormState::IDLE);
    CHECK(worm.animation.glyph == 0x8001D5);
}

TEST_CASE("a worm entering the water stops stepping past walls and treads water", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.steps_past_walls = 1;
    enter(match, WormState::SWIMMING);
    CHECK(worm.entity.block.steps_past_walls == 0);
    CHECK(worm.entity.block.bounce_y == Fixed::from_raw(39321));
    // It sinks in (475), then treads water (481).
    CHECK(worm.animation.glyph == 475);
    CHECK(worm.animation.queue[1].glyph == 481);
    CHECK(worm.animation.tail == 2);
}

TEST_CASE("a worm already treading water keeps treading", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    playing(worm, WormState::IDLE, 469);
    enter(match, WormState::SWIMMING);
    CHECK(worm.animation.glyph == 469);
    CHECK(worm.animation.queue[0].glyph == 472);
    CHECK(worm.animation.queue[1].glyph == 481);
    CHECK(worm.animation.tail == 2);
}

TEST_CASE("a worm leaving the water steps past walls again and stops bouncing", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    enter(match, WormState::SWIMMING);
    enter(match, WormState::IDLE);
    CHECK(worm.entity.block.steps_past_walls == 1);
    CHECK(worm.entity.block.bounce_y == Fixed());
}

TEST_CASE("a worm drowning from the water keeps the water's settings from logic version 152", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    enter(match, WormState::SWIMMING);
    enter(match, WormState::DROWNING);
    CHECK(worm.entity.block.steps_past_walls == 0);
    CHECK(worm.entity.block.bounce_y == Fixed::from_raw(39321));
    // It sinks from treading water.
    CHECK(worm.animation.glyph == 627);

    TestMatch old({1});
    time_sprites(old.state);
    old.state.settings.logic_version = 151;
    enter(old, WormState::SWIMMING);
    enter(old, WormState::DROWNING);
    CHECK(old.worm(1, 1).entity.block.steps_past_walls == 1);
    CHECK(old.worm(1, 1).entity.block.bounce_y == Fixed());
}

TEST_CASE("a jumping worm does not step past walls until it lands", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.steps_past_walls = 1;
    enter(match, WormState::JUMPING);
    CHECK(worm.entity.block.steps_past_walls == 0);
    // A jump entered again is no jump left.
    worm.entity.block.steps_past_walls = 1;
    enter(match, WormState::JUMPING);
    CHECK(worm.entity.block.steps_past_walls == 0);
    enter(match, WormState::LANDING);
    CHECK(worm.entity.block.steps_past_walls == 1);
}

TEST_CASE("state FIRE_PUNCH drops collision layer 4 until the worm leaves it", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.collides_with = 0xF;
    enter(match, WormState::FIRE_PUNCH);
    CHECK(worm.entity.block.collides_with == 0xBu);
    enter(match, WormState::IDLE);
    CHECK(worm.entity.block.collides_with == 0xFu);
}

TEST_CASE("the parachute takes the wind by its weapon's option percent and slows the worm", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.setup.weapons[9].options = 50;
    worm.block.weapon = 9;
    enter(match, WormState::PARACHUTE);
    CHECK(worm.entity.block.wind_scale == Fixed::from_raw(0x8000));
    CHECK(worm.entity.block.speed_scale == Fixed::from_raw(52428));
    // It opens (287) and hangs (288).
    CHECK(worm.animation.glyph == 287);
    CHECK(worm.animation.queue[1].glyph == 288);
    enter(match, WormState::FALLING);
    CHECK(worm.entity.block.wind_scale == Fixed());
    CHECK(worm.entity.block.speed_scale == Fixed::from_raw(0x10000));
    // A weapon past the table reads the first entry.
    match.state.setup.weapons[0].options = 25;
    worm.block.weapon = 200;
    stand(worm);
    enter(match, WormState::PARACHUTE);
    CHECK(worm.entity.block.wind_scale == Fixed::from_raw(0x4000));
}

TEST_CASE("states KAMIKAZE and SUICIDE_BOMBER take the worm out of the settle pass and the collisions",
          "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.block.saved_collides_with = 0x22;

    for (const WormState state : {WormState::KAMIKAZE, WormState::SUICIDE_BOMBER}) {
        stand(worm);
        worm.entity.block.targetable = 1;
        worm.entity.block.collides_with = 6;
        enter(match, state);
        CAPTURE(state);
        CHECK(worm.entity.block.settle_hold == 1);
        CHECK(worm.entity.block.targetable == 0u);
        CHECK(worm.entity.block.collides_with == 0x400000u);
        enter(match, WormState::IDLE);
        CHECK(worm.entity.block.settle_hold == 0);
        CHECK(worm.entity.block.targetable == 1u);
        CHECK(worm.entity.block.collides_with == 0x22u);
    }
}

TEST_CASE("the ninja rope's third option byte picks how it swings", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    weapon_def(match.state.setup, Weapon::NINJA_ROPE).options = 0x10000;
    worm.block.thrusting = 1;
    enter(match, WormState::NINJA_ROPE);
    CHECK(worm.block.thrusting == 0);
    CHECK(worm.entity.block.boost_angle == 8519);
    CHECK(worm.entity.block.air_resistance == Fixed::from_raw(64552));
    // Only the third byte counts.
    weapon_def(match.state.setup, Weapon::NINJA_ROPE).options = 0x1000000;
    stand(worm);
    enter(match, WormState::NINJA_ROPE);
    CHECK(worm.entity.block.boost_angle == 15073);
    CHECK(worm.entity.block.air_resistance == Fixed::from_raw(65208));
}

TEST_CASE("on the bungee the worm swings like the plain rope", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    weapon_def(match.state.setup, Weapon::NINJA_ROPE).options = 0x10000;
    worm.block.thrusting = 1;
    enter(match, WormState::BUNGEE);
    CHECK(worm.block.thrusting == 0);
    // The entry doubles the plain rope's boost angle.
    CHECK(worm.entity.block.boost_angle == 30146);
    CHECK(worm.entity.block.air_resistance == Fixed::from_raw(65208));
}

TEST_CASE("a flung worm entering a state leaves its arc and takes the scheme's fall damage", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.settings.fall_damage = 7;
    worm.entity.block.projectile_physics = 1;
    worm.entity.block.arc_steps = 2;
    worm.entity.arc = {{1, 0}, {1, 0}};
    enter(match, WormState::FALLING);
    CHECK(worm.entity.block.projectile_physics == 0);
    CHECK(worm.entity.arc.empty());
    CHECK(worm.block.fall_damage == 7u);
    CHECK(worm.animation.glyph == 510);
}

TEST_CASE("leaving the jet pack puts its flames out and takes the scheme's fall damage", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    match.state.settings.fall_damage = 7;
    worm.entity.block.state = std::to_underlying(WormState::JET_PACK);
    worm.block.thrust_x = 5;
    worm.block.thrust_y = 6;
    enter(match, WormState::FALLING);
    CHECK(worm.block.thrust_x == 0);
    CHECK(worm.block.thrust_y == 0);
    CHECK(worm.block.fall_damage == 7u);
    // Started again, it does not leave it, but the flames go out all the same.
    worm.entity.block.state = std::to_underlying(WormState::JET_PACK);
    worm.block.thrust_x = 5;
    worm.block.fall_damage = 0;
    worm.block.probe_ground = 0;
    enter(match, WormState::JET_PACK);
    CHECK(worm.block.thrust_x == 0);
    CHECK(worm.block.fall_damage == 7u);
    CHECK(worm.block.probe_ground == 0u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("state TELEPORTING holds the worm still and out of reach", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.speed_x = Fixed::from_int(2);
    worm.entity.block.speed_y = Fixed::from_int(3);
    worm.entity.block.targetable = 1;
    enter(match, WormState::TELEPORTING);
    CHECK(worm.entity.block.speed_x == Fixed());
    CHECK(worm.entity.block.speed_y == Fixed());
    CHECK(worm.entity.block.targetable == 0u);
    // From logic version 217 it also holds explosion impulses back.
    CHECK(worm.entity.block.settle_hold == -1);
    worm.block.placement_owed = 1;
    enter(match, WormState::IDLE);
    CHECK(worm.entity.block.settle_hold == 0);
    CHECK(worm.entity.block.targetable == 1u);
    CHECK(worm.block.placement_owed == 0);

    match.state.settings.logic_version = 216;
    enter(match, WormState::TELEPORTING);
    CHECK(worm.entity.block.settle_hold == 1);
}

TEST_CASE("charging a shot stops the weapon retracting", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.block.weapon_retracting = 1;
    enter(match, WormState::CHARGING);
    CHECK(worm.block.weapon_retracting == 0);
}

TEST_CASE("a knocked or flying worm starts tumbling from upright", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state : {WormState::KNOCKED, WormState::FLYING}) {
        stand(worm);
        worm.entity.block.angle = 0x1234;
        enter(match, state);
        CAPTURE(state);
        CHECK(worm.entity.block.angle == 0u);
        CHECK(worm.animation.glyph == 148);
    }
}

TEST_CASE("a hard landing plays its animation and draws the landing voice", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.block.hard_landing = 1;
    enter(match, WormState::LANDING_HARD);
    CHECK(worm.animation.glyph == 292);
    CHECK(match.state.data.random.match_random == after_draws(1));
    CHECK(worm.block.probe_ground == 1u);
}

TEST_CASE("a worm that slid to a stop lands by how hard it was hit", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    playing(worm, WormState::SLIDING, 513);
    worm.block.max_impact_y = 0x80000;
    enter(match, WormState::LANDING_HARD);
    CHECK(worm.animation.glyph == 295);
    playing(worm, WormState::SLIDING, 513);
    worm.block.max_impact_y = 0x80001;
    enter(match, WormState::LANDING_HARD);
    CHECK(worm.animation.glyph == 298);
    // From anything else the landing plays nothing and draws nothing.
    playing(worm, WormState::FALLING, 510);
    enter(match, WormState::LANDING_HARD);
    CHECK(worm.animation.glyph == 0);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("the jump's wind-up turns the worm the way its keys point", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.facing = -1;
    block.right_held = 1;
    enter(match, WormState::JUMP_WIND_UP);
    CHECK(block.facing == 1);
    CHECK(worm.animation.glyph == 269);

    stand(worm);
    block.right_held = 0;
    block.left_held = 1;
    enter(match, WormState::JUMP_WIND_UP);
    CHECK(block.facing == -1);

    // Both keys cancel out.
    stand(worm);
    block.right_held = 1;
    enter(match, WormState::JUMP_WIND_UP);
    CHECK(block.facing == -1);

    stand(worm);
    block.left_held = 0;
    block.facing_locked = 1;
    enter(match, WormState::JUMP_WIND_UP);
    CHECK(block.facing == -1);

    // Before logic version -1 the keys do not turn it.
    stand(worm);
    block.facing_locked = 0;
    match.state.settings.logic_version = -2;
    enter(match, WormState::JUMP_WIND_UP);
    CHECK(block.facing == -1);
}

TEST_CASE("a jump plays its take-off and a backflip its own", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    enter(match, WormState::JUMPING);
    CHECK(worm.animation.glyph == 508);
    stand(worm);
    worm.block.backflip = 1;
    enter(match, WormState::JUMPING);
    CHECK(worm.animation.glyph == 279);
}

TEST_CASE("a landing plays by what the worm landed from", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    playing(worm, WormState::PARACHUTE, 288);
    enter(match, WormState::LANDING);
    CHECK(worm.animation.glyph == 289);
    CHECK(worm.block.probe_ground == 1u);

    playing(worm, WormState::FALLING, 384);
    enter(match, WormState::LANDING);
    CHECK(worm.animation.glyph == 385);

    // Six pixels a frame or faster either way is a heavy landing.
    struct SpeedCase {
        std::int32_t speed_y;
        std::int32_t glyph;
    };

    const std::array cases{SpeedCase{393216, 275}, SpeedCase{-393216, 275}, SpeedCase{393215, 272}};
    for (const SpeedCase& entry : cases) {
        playing(worm, WormState::FALLING, 510);
        worm.entity.block.speed_y = Fixed::from_raw(entry.speed_y);
        enter(match, WormState::LANDING);
        CAPTURE(entry.speed_y);
        CHECK(worm.animation.glyph == entry.glyph);
    }
}

TEST_CASE("a fallen worm lies still with its last words ahead", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.speed_x = Fixed::from_int(3);
    entity.speed_y = Fixed::from_int(4);
    entity.spin = 5;
    worm.block.last_words_said = 1;
    enter(match, WormState::FALLEN);
    CHECK(worm.animation.glyph == 506);
    CHECK(entity.speed_x == Fixed());
    CHECK(entity.speed_y == Fixed());
    CHECK(entity.spin == 0);
    CHECK(entity.settle_hold == 1);
    CHECK(worm.block.last_words_said == 0);
}

TEST_CASE("a worm going off the side stops and collides with the landscape alone", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    entity.speed_x = Fixed::from_int(3);
    entity.speed_y = Fixed::from_int(4);
    entity.spin = 5;
    entity.collides_with = 0xFF;
    enter(match, WormState::OFF_SIDE);
    CHECK(worm.animation.glyph == 640);
    CHECK(entity.collides_with == 2u);
    CHECK(entity.speed_x == Fixed());
    CHECK(entity.speed_y == Fixed());
    CHECK(entity.spin == 0);
    CHECK(entity.settle_hold == 1);
}

TEST_CASE("a drowning worm loses all its health, shows the loss and is counted once", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    const Worm& worm = match.worm(1, 1);
    enter(match, WormState::DROWNING);
    CHECK(worm.animation.glyph == 640);
    CHECK(worm.entity.block.collides_with == 0x400000u);
    CHECK(match.record(1, 1).health == 0);
    CHECK(worm.block.damage_taken == 100);
    CHECK(damage_figure(worm.block) == "100");
    CHECK(match.state.transient.drowning_worms == 1);
    CHECK(worm.block.drowning_counted == 1u);
    // Again, with no health left to lose and already counted.
    enter(match, WormState::DROWNING);
    CHECK(worm.block.damage_taken == 100);
    CHECK(match.state.transient.drowning_worms == 1);
    // Before logic version 77 every drowning counts.
    match.state.settings.logic_version = 76;
    enter(match, WormState::DROWNING);
    CHECK(match.state.transient.drowning_worms == 2);
}

TEST_CASE("states without an animation of their own keep the one playing", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state : {WormState::AWAITING_SPAWN, WormState::LANDED_DEAD, WormState::DEAD}) {
        playing(worm, WormState::IDLE, 185);
        enter(match, state);
        CAPTURE(state);
        CHECK(worm.animation.glyph == 185);
    }
}

TEST_CASE("walking, the falls and the tumbles start their animations", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    const std::array cases{StateCase{WormState::WALKING, 137},        StateCase{WormState::AXE, 400},
                           StateCase{WormState::SUICIDE_BOMBER, 375}, StateCase{WormState::FALLING, 510},
                           StateCase{WormState::SLIDING, 513},        StateCase{WormState::TUMBLING, 149},
                           StateCase{WormState::TUMBLING_NEW, 149}};
    for (const StateCase& entry : cases) {
        playing(worm, WormState::IDLE, 185);
        enter(match, entry.state);
        CAPTURE(entry.state);
        CHECK(worm.animation.glyph == entry.expected);
        CHECK(worm.animation.tail == 1);
    }
}

TEST_CASE("the states wh-sim does not port yet are noted", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    struct NoteCase {
        WormState state;
        std::string_view note;
    };

    const std::array cases{
        NoteCase{WormState::AIMING, "a worm taking aim without a weapon"},
    };

    for (const NoteCase& entry : cases) {
        stand(worm);
        match.state.unported.parts.clear();
        enter(match, entry.state);
        CAPTURE(entry.state);
        CHECK(state_of(worm) == entry.state);
        CHECK(noted(match.state, entry.note));
    }
}

TEST_CASE("a worm leaving the Blow Torch's state stops holding its impulses back", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::BLOW_TORCH);
    worm.entity.block.settle_hold = -1;
    enter(match, WormState::IDLE);
    CHECK(worm.entity.block.settle_hold == 0);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a worm leaving a weapon state puts its weapon away once its shots are spent", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state :
         {WormState::CHARGING, WormState::FIRING, WormState::RECOIL, WormState::BURST_PAUSE, WormState::FIRE_PUNCH,
          WormState::KAMIKAZE, WormState::PNEUMATIC_DRILL, WormState::TELEPORTING, WormState::SHOOTING_ROPE,
          WormState::BLOW_TORCH, WormState::AXE, WormState::SETTLING, WormState::SUICIDE_BOMBER,
          WormState::FIRING_AGAIN}) {
        stand(worm);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.weapon = 5;
        worm.block.shots = 2;
        worm.block.shot_limit = 2;
        enter(match, WormState::IDLE);
        CAPTURE(state);
        // Utility is the exception.
        CHECK(worm.block.weapon == (state == WormState::SHOOTING_ROPE ? 5u : 0u));
    }
}

TEST_CASE("the weapon stays out while the worm keeps it out, has shots left or a cooldown runs", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    const auto ready = [&](WormState state, std::int32_t shots, std::uint32_t cooldown) {
        stand(worm);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.weapon = 5;
        worm.block.shots = shots;
        worm.block.shot_limit = 2;
        worm.block.repeat_count = cooldown;
    };
    ready(WormState::CHARGING, 2, 0);
    enter(match, WormState::FIRING);
    CHECK(worm.block.weapon == 5u);
    ready(WormState::CHARGING, 1, 0);
    enter(match, WormState::IDLE);
    CHECK(worm.block.weapon == 5u);
    ready(WormState::CHARGING, 2, 1);
    enter(match, WormState::IDLE);
    CHECK(worm.block.weapon == 5u);
    // Out of a state that is not a weapon's, nothing is put away.
    ready(WormState::WALKING, 2, 0);
    enter(match, WormState::IDLE);
    CHECK(worm.block.weapon == 5u);
}

TEST_CASE("the turn keeps running while the worm keeps its weapon out", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    FrameBlock& frame = match.state.data.frame;
    enter(match, WormState::CHARGING);
    CHECK(match.record(1, 1).turn_running == 1u);
    CHECK(frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
    // Settling after a weapon keeps it too (its Nuclear Bomb's rising water
    // holds the physics, tested with the bomb).
    enter(match, WormState::SETTLING);
    CHECK(match.record(1, 1).turn_running == 1u);
    // A weapon move or a cooldown keeps it too.
    stand(worm);
    worm.block.rope_flying = 1;
    enter(match, WormState::IDLE);
    CHECK(match.record(1, 1).turn_running == 1u);
    CHECK(frame.physics_countdown == 12);
    worm.block.rope_flying = 0;
    worm.block.repeat_count = 1;
    enter(match, WormState::IDLE);
    CHECK(match.record(1, 1).turn_running == 1u);
    worm.block.repeat_count = 0;
    enter(match, WormState::IDLE);
    CHECK(match.record(1, 1).turn_running == 0u);
    // A countdown held below -12 stays where it is.
    frame.physics_countdown = -13;
    enter(match, WormState::CHARGING);
    CHECK(frame.physics_countdown == -13);
}

TEST_CASE("under the idle-position rule a worm about to drown goes back where it stood, once", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    match.state.settings.capture_idle_position = true;
    worm.unhashed.idle_x = Fixed::from_int(50).raw();
    worm.unhashed.idle_y = Fixed::from_int(400).raw();
    entity.x = Fixed::from_int(70);
    entity.y = Fixed::from_int(600);
    // Other states are entered as they are.
    enter(match, WormState::FALLING);
    CHECK(worm_state_of(entity) == WormState::FALLING);
    CHECK(entity.x == Fixed::from_int(70));

    entity.speed_x = Fixed::from_int(1);
    entity.speed_y = Fixed::from_int(2);
    entity.projectile_physics = 1;
    enter(match, WormState::DROWNING);
    CHECK(worm_state_of(entity) == WormState::IDLE);
    CHECK(entity.x == Fixed::from_int(50));
    CHECK(entity.y == Fixed::from_int(400));
    CHECK(entity.speed_x == Fixed());
    CHECK(entity.speed_y == Fixed());
    CHECK(entity.projectile_physics == 0);
    CHECK(worm.unhashed.captured == 1);
    CHECK(match.record(1, 1).health == 100);
    // Once only.
    enter(match, WormState::DROWNING);
    CHECK(worm_state_of(entity) == WormState::DROWNING);
}

TEST_CASE("with floor-shift rounding from logic version 130 a worm still where it stood drowns", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    match.state.settings.capture_idle_position = true;
    match.state.settings.early_emulation = true;
    const auto drown = [&](std::int32_t version, std::int32_t speed_x, std::int32_t idle_x) {
        stand(worm);
        worm.unhashed.captured = 0;
        worm.unhashed.idle_x = idle_x;
        match.state.settings.logic_version = version;
        entity.speed_x = Fixed::from_raw(speed_x);
        enter(match, WormState::DROWNING);
        return worm_state_of(entity);
    };
    const std::int32_t here = entity.x.raw();
    CHECK(drown(400, 0, here) == WormState::DROWNING);
    // Before 130, moving, or anywhere else, it goes back.
    CHECK(drown(129, 0, here) == WormState::IDLE);
    CHECK(drown(400, 1, here) == WormState::IDLE);
    CHECK(drown(400, 0, here + 1) == WormState::IDLE);
}

TEST_CASE("a worm without a weapon has nothing to drop", "[worm state]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    worm.block.shots = 3;
    drop(match);
    CHECK(state_of(worm) == WormState::AIMING);
    CHECK(worm.block.shots == 3);
}

TEST_CASE("dropping the weapon makes an aiming or shooting worm stand", "[worm state]") {
    TestMatch match({1});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);

    for (const WormState state : {WormState::AIMING, WormState::CHARGING}) {
        stand(worm);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.weapon = 5;
        worm.block.aim_shown = 1;
        worm.block.shots = 1;
        worm.block.shot_limit = 2;
        worm.block.repeat_count = 1;
        drop(match);
        CAPTURE(state);
        CHECK(state_of(worm) == WormState::IDLE);
        CHECK(worm.block.weapon == 0u);
        CHECK(worm.block.aim_shown == 0u);
        CHECK(worm.block.shots == 0);
        CHECK(worm.block.shot_limit == 0);
        CHECK(worm.block.repeat_count == 0u);
    }
}

TEST_CASE("a walking worm drops its weapon and walks on", "[worm state]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    worm.block.weapon = 5;
    drop(match);
    CHECK(state_of(worm) == WormState::WALKING);
    CHECK(worm.block.weapon == 0u);
}

TEST_CASE("before logic version 101 a dropped weapon's cooldown runs on", "[worm state]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.settings.logic_version = 100;
    worm.block.weapon = 5;
    worm.block.repeat_count = 1;
    drop(match);
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.repeat_count == 1u);
}
