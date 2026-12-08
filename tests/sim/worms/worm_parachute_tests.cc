// SPDX-License-Identifier: GPL-3.0-or-later
// The Parachute (worm_parachute.cc): opened, by the fire key in the air or
// by a fast fall, and the keys on it.
#include <world/entities.hh>
#include <worms/worm.hh>
#include <worms/worm_parachute.hh>

#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_used.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr auto PARACHUTE = static_cast<std::size_t>(Weapon::PARACHUTE);

// Worm 1 at (32, 40) of an empty landscape, its turn running, the
// parachute in hand: a wind scale of 50 percent. Its sprites play at once.
TestWorld chuter() {
    TestWorld match;
    for (auto& timing : match.state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }

    WeaponDef& weapon = match.state.setup.weapons[PARACHUTE];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::PARACHUTE);
    weapon.options = 50;
    match.place_worm(1, 1, 32, 40);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon = PARACHUTE;
    block.active = 1;
    block.has_turn = 1;
    return match;
}

template <typename F>
void as_worm(TestWorld& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

}  // namespace

TEST_CASE("the parachute opens: state PARACHUTE, the shot counted, the weapon put away", "[parachute]") {
    TestWorld match = chuter();
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.aim_shown = 7;
    block.weapon_power = Fixed::from_int(1);
    block.burst_shots = 3;
    block.burst_length = 4;
    as_worm(match, [](Worm& opener, MatchDelivery& delivery) { open_parachute(opener, delivery); });
    CHECK(state_of(worm) == WormState::PARACHUTE);
    CHECK(block.aim_shown == 0u);
    CHECK(block.weapon_power == Fixed{});
    CHECK(block.burst_shots == 1);
    CHECK(block.burst_length == 1);
    // It drifts on half the wind, slowed to 0.8 a frame.
    CHECK(worm.entity.block.wind_scale == Fixed::from_raw(0x8000));
    CHECK(worm.entity.block.speed_scale == Fixed::from_raw(52428));
    // The shot counted, then the weapon put away (messages WEAPON_USED and WEAPON_PUT_AWAY); no
    // launch is left to port.
    CHECK(match.events.told<WeaponUsed>().size() == 1u);
    CHECK(match.events.told<WeaponPutAway>().size() == 1u);
    CHECK(block.weapon == 0u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the fire key in the air opens the parachute and marks the turn ready", "[parachute]") {
    TestWorld match = chuter();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FALLING);
    match.deliver(match.worm_id(1, 1), Message{.id = MessageId::FIRE});
    CHECK(state_of(worm) == WormState::PARACHUTE);
    CHECK(match.state.transient.sync.ready == 1u);
    CHECK(match.events.told<WeaponUsed>().size() == 1u);
}

TEST_CASE("a falling worm opens the parachute in its hand only while its turn runs", "[parachute]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        std::uint32_t weapon;
        std::uint32_t has_turn;
        std::uint32_t turn_ending;
        bool opens;
    };

    for (const Case test :
         {Case{AimStyle::IN_PLACE, 12, PARACHUTE, 1, 0, true}, Case{AimStyle::IN_PLACE, 6, PARACHUTE, 1, 0, false},
          Case{AimStyle::PLACED, 12, PARACHUTE, 1, 0, false}, Case{AimStyle::IN_PLACE, 12, 0, 1, 0, false},
          Case{AimStyle::IN_PLACE, 12, PARACHUTE, 0, 0, false}, Case{AimStyle::IN_PLACE, 12, PARACHUTE, 1, 1, false}}) {
        CAPTURE(test.aim_style, test.type, test.weapon, test.has_turn, test.turn_ending);
        TestWorld match = chuter();
        WeaponDef& weapon = match.state.setup.weapons[PARACHUTE];
        weapon.aim_style = test.aim_style;
        weapon.type = test.type;
        WormBlock& block = match.worm(1, 1).block;
        block.weapon = test.weapon;
        block.has_turn = test.has_turn;
        block.turn_ending = test.turn_ending;
        as_worm(match, [](Worm& worm, MatchDelivery& delivery) { open_held_parachute(worm, delivery); });
        CHECK((state_of(match.worm(1, 1)) == WormState::PARACHUTE) == test.opens);
    }
}

TEST_CASE("each key on the parachute pushes the worm by half the gravity", "[parachute]") {
    struct Case {
        std::uint32_t up;
        std::uint32_t down;
        std::uint32_t left;
        std::uint32_t right;
        std::int32_t dx;  // in half gravities
        std::int32_t dy;
    };

    for (const Case test : {Case{0, 0, 0, 1, 1, 0}, Case{0, 0, 1, 0, -1, 0}, Case{1, 0, 0, 0, 0, -1},
                            Case{0, 1, 0, 0, 0, 1}, Case{1, 1, 1, 1, 0, 0}, Case{0, 0, 0, 0, 0, 0}}) {
        CAPTURE(test.up, test.down, test.left, test.right);
        TestWorld keyed = chuter();
        keyed.state.world.water.gravity = 0x1235;
        WormBlock& block = keyed.worm(1, 1).block;
        block.up_held = test.up;
        block.down_held = test.down;
        block.left_held = test.left;
        block.right_held = test.right;
        as_worm(keyed, [](Worm& worm, MatchDelivery& delivery) { parachute_keys(worm, delivery); });
        // The same push given directly: half of 0x1235 rounds toward zero.
        TestWorld pushed = chuter();
        as_worm(pushed, [&test](Worm&, MatchDelivery& delivery) {
            impulse(delivery, delivery.self(), test.dx * 0x91A, test.dy * 0x91A, 0);
        });
        CHECK(keyed.worm(1, 1).entity.block.speed_x == pushed.worm(1, 1).entity.block.speed_x);
        CHECK(keyed.worm(1, 1).entity.block.speed_y == pushed.worm(1, 1).entity.block.speed_y);
    }
}
