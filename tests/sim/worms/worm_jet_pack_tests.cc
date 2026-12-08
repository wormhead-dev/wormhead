// SPDX-License-Identifier: GPL-3.0-or-later
// The Jet Pack (worm_jet_pack.cc): its launch, state JET_PACK's entry, its keys,
// its frame and its leaving.
#include <weapons/launch.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_jet_pack.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr auto JET_PACK = static_cast<std::size_t>(Weapon::JET_PACK);

// Worm 1 in the air at (32, 10) of the 64 pixel test landscape, its turn
// running, gravity 0.3 a frame, the Jet Pack's tank 30 units.
TestWorld flyer(std::int32_t fuel = 30) {
    TestWorld match({1, 1});
    for (auto& timing : match.state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }

    match.state.world.water.gravity = 0x4CCC;
    WeaponDef& weapon = match.state.setup.weapons[JET_PACK];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::JET_PACK);
    weapon.options = fuel;
    match.place_worm(1, 1, 32, 10);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon = JET_PACK;
    block.has_turn = 1;
    return match;
}

template <typename F>
void as_worm(TestWorld& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

void take_off(TestWorld& match) {
    as_worm(match, [](Worm& worm, MatchDelivery& delivery) { set_state(worm, WormState::JET_PACK, delivery); });
}

WormState state_of(TestWorld& match) { return static_cast<WormState>(match.worm(1, 1).entity.block.state); }

}  // namespace

TEST_CASE("the Jet Pack's launch puts the worm on it, the tank full and the body leaning", "[jet pack]") {
    for (const std::int32_t facing : {1, -1}) {
        TestWorld match = flyer();
        WormBlock& block = match.worm(1, 1).block;
        block.facing = facing;
        block.thrust_x = 5;
        block.unknown_2 = 6;
        as_worm(match, [&](Worm&, MatchDelivery& delivery) {
            launch_shot(delivery, match.state.setup.weapons[JET_PACK], LaunchParams{});
        });
        CHECK(state_of(match) == WormState::JET_PACK);
        CHECK(block.jet_pack_fuel == 30 << 16);
        CHECK(block.jet_pack_lean == facing * 0x38000);
        CHECK(block.jet_pack_lean_target == facing * 0x38000);
        CHECK(block.thrust_x == 0);
        CHECK(block.unknown_2 == 0);
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("the walking keys push the jet pack sideways and turn the worm; up lifts it", "[jet pack]") {
    struct Case {
        bool left;
        bool right;
        bool up;
        std::int32_t facing;
        std::int32_t speed_x;
        std::int32_t speed_y;
    };

    // Five thirds of 0.3 is 0x7FFE; half of it 0x3FFF.
    for (const Case& test : {Case{true, false, false, -1, -0x3FFF, 0}, Case{false, true, true, 1, 0x3FFF, -0x7FFE},
                             Case{false, false, true, 1, 0, -0x7FFE}, Case{false, false, false, 1, 0, 0}}) {
        INFO("left " << test.left << " right " << test.right << " up " << test.up);
        TestWorld match = flyer();
        take_off(match);
        Worm& worm = match.worm(1, 1);
        worm.block.left_held = test.left ? 1 : 0;
        worm.block.right_held = test.right ? 1 : 0;
        worm.block.up_held = test.up ? 1 : 0;
        worm.block.thrust_x = 0xF000;
        as_worm(match, [](Worm& self, MatchDelivery& delivery) { jet_pack_keys(self, delivery); });
        CHECK(worm.block.facing == test.facing);
        CHECK(worm.entity.block.speed_x.raw() == test.speed_x);
        CHECK(worm.entity.block.speed_y.raw() == test.speed_y);
        CHECK(worm.block.thrust_x == (test.left != test.right ? 0x10000 : 0xF000));
        CHECK(worm.block.thrust_y == (test.up ? 19660 : 0));
    }
}

TEST_CASE("the scheme's limit holds the jet pack's speed each way", "[jet pack]") {
    for (const std::int32_t speed : {0x30000, -0x30000, 0x8000}) {
        TestWorld match = flyer();
        match.state.settings.jet_pack_speed_limit = 0x10000;
        take_off(match);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.speed_x = Fixed::from_raw(speed);
        worm.entity.block.speed_y = Fixed::from_raw(-speed);
        as_worm(match, [](Worm& self, MatchDelivery& delivery) { jet_pack_keys(self, delivery); });
        const std::int32_t held = speed > 0x10000 ? 0x10000 : speed < -0x10000 ? -0x10000 : speed;
        CHECK(worm.entity.block.speed_x.raw() == held);
        CHECK(worm.entity.block.speed_y.raw() == -held);
    }
}

TEST_CASE("the jet pack's flames burn fuel and die down; the body leans toward the facing", "[jet pack]") {
    TestWorld match = flyer();
    take_off(match);
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.facing = -1;
    block.thrust_x = 0x10000;
    block.thrust_y = 0x8000;
    const std::int32_t fuel = block.jet_pack_fuel;
    as_worm(match, [](Worm& self, MatchDelivery& delivery) { tick_jet_pack(self, delivery); });
    CHECK(block.jet_pack_fuel == fuel - (0x18000 / 10));
    CHECK(block.jet_pack_lean_target == -0x38000);
    // From 3.5 toward -3.5 by a tenth, at least 1.0: here 1.0.
    CHECK(block.jet_pack_lean == 0x38000 - 0x10000);
    CHECK(block.thrust_x == 0x10000 - 6553);
    CHECK(block.thrust_y == 0x8000 - 6553);
    // Leaning 2.8: two sprites past the upright one.
    CHECK(worm.animation.glyph == 168);
}

TEST_CASE("a jet pack leaning less than half a unit shows the upright sprite", "[jet pack]") {
    TestWorld match = flyer();
    take_off(match);
    Worm& worm = match.worm(1, 1);
    worm.block.jet_pack_lean = -0x17000;
    as_worm(match, [](Worm& self, MatchDelivery& delivery) { tick_jet_pack(self, delivery); });
    CHECK(worm.block.jet_pack_lean == -0x7000);
    CHECK(worm.animation.glyph == 170);
}

TEST_CASE("an empty tank drops the worm off the jet pack; a held charge burns nothing", "[jet pack]") {
    TestWorld match = flyer();
    take_off(match);
    WormBlock& block = match.worm(1, 1).block;
    block.thrust_x = 0x10000;
    block.jet_pack_fuel = 100;
    block.charge_suspended = 1;
    as_worm(match, [](Worm& self, MatchDelivery& delivery) { tick_jet_pack(self, delivery); });
    CHECK(block.jet_pack_fuel == 100);
    block.charge_suspended = 0;
    as_worm(match, [](Worm& self, MatchDelivery& delivery) { tick_jet_pack(self, delivery); });
    CHECK(block.jet_pack_fuel == 0);
    CHECK(state_of(match) == WormState::IDLE);
    // An empty tank on the pack burns nothing more.
    take_off(match);
    block.jet_pack_fuel = 0;
    block.thrust_x = 0x10000;
    as_worm(match, [](Worm& self, MatchDelivery& delivery) { tick_jet_pack(self, delivery); });
    CHECK(block.jet_pack_fuel == 0);
    CHECK(state_of(match) == WormState::JET_PACK);
}

TEST_CASE("an endless tank counts the fuel burned", "[jet pack]") {
    TestWorld match = flyer(0);
    take_off(match);
    WormBlock& block = match.worm(1, 1).block;
    CHECK(block.jet_pack_fuel == 0);
    block.thrust_y = 0x10000;
    as_worm(match, [](Worm& self, MatchDelivery& delivery) { tick_jet_pack(self, delivery); });
    CHECK(block.jet_pack_fuel == 0x10000 / 10);
}

TEST_CASE("leaving the jet pack, the worm measures the slope from logic version 78", "[jet pack]") {
    for (const auto& [version, probes] : {std::pair{78, 1U}, std::pair{77, 0U}}) {
        TestWorld match = flyer();
        match.state.settings.logic_version = version;
        take_off(match);
        match.worm(1, 1).block.probe_ground = 0;
        as_worm(match, [](Worm& worm, MatchDelivery& delivery) { set_state(worm, WormState::FALLING, delivery); });
        CHECK(match.worm(1, 1).block.probe_ground == probes);
    }
}
