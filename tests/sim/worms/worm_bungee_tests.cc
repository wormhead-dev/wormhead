// SPDX-License-Identifier: GPL-3.0-or-later
// The Bungee (worm_bungee.cc): the drop off a ledge, state BUNGEE's
// entry and frame and its keys.
#include <world/line.hh>
#include <worms/worm_bungee.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

constexpr auto BUNGEE = static_cast<std::size_t>(Weapon::BUNGEE);

// Worm 1 a pixel at (32, 10) of the 64 pixel test landscape, its turn
// running, the Bungee in hand; gravity 2 pixels a frame (so a fall of 6
// pixels reaches the release speed) and the water at row 60.
TestWorld jumper(std::int32_t version = 400) {
    TestWorld match({1, 1});
    match.state.settings.logic_version = version;
    match.state.world.water.gravity = 0x20000;
    match.state.data.frame.water_level = 60;
    WeaponDef& weapon = match.state.setup.weapons[BUNGEE];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::BUNGEE);
    match.place_worm(1, 1, 32, 10);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon = BUNGEE;
    block.active = 1;
    block.has_turn = 1;
    return match;
}

template <typename F>
void as_worm(TestWorld& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

void off_ledge(TestWorld& match) {
    as_worm(match, [](Worm& worm, MatchDelivery& delivery) { bungee_off_ledge(worm, delivery); });
}

WormState state_of(TestWorld& match) { return static_cast<WormState>(match.worm(1, 1).entity.block.state); }

}  // namespace

TEST_CASE("a worm walking off a ledge with the Bungee drops on it", "[bungee]") {
    TestWorld match = jumper();
    match.solid(0, 40, 64, 64);
    match.state.data.frame.physics_countdown = 0;
    off_ledge(match);
    Worm& worm = match.worm(1, 1);
    CHECK(state_of(match) == WormState::BUNGEE);
    // 12 pixels below where it stood, on a line from there.
    CHECK(worm.entity.block.y == px(22));
    CHECK(worm.entity.block.arc_a == px(32));
    CHECK(worm.entity.block.arc_b == px(10));
    CHECK(worm.entity.block.arc_phase == 0xC0000);
    // The ground is 29 pixels below (row 39 free): 7/8 of that less 50.
    CHECK(worm.block.bungee_rest_length == ((29 * 0xE0000) >> 4) - 0x320000);
    // The shot was taken and the weapon put away.
    CHECK(worm.block.shots == 0);
    CHECK(worm.block.burst_shots == 1);
    CHECK(worm.block.burst_length == 1);
    CHECK(worm.block.weapon == 0u);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(worm.entity.block.boost_angle == 30146);
}

TEST_CASE("before logic version 71 the rest length is 7/8 of the drop, truncated", "[bungee]") {
    TestWorld match = jumper(70);
    match.solid(0, 40, 64, 64);
    off_ledge(match);
    CHECK(match.worm(1, 1).block.bungee_rest_length == (29 * 0x70000) / 8 - 0x320000);
}

TEST_CASE("the drop runs to the water when nothing is below", "[bungee]") {
    for (const auto& [water, drop] : {std::pair{30, 20}, std::pair{14, 4}}) {
        TestWorld match = jumper();
        match.state.data.frame.water_level = water;
        off_ledge(match);
        CHECK(state_of(match) == WormState::BUNGEE);
        CHECK(match.worm(1, 1).block.bungee_rest_length == ((drop * 0xE0000) >> 4) - 0x320000);
    }
}

TEST_CASE("a drop shorter than the fall to release speed takes no bungee", "[bungee]") {
    // At 4 pixels a frame under a gravity of 1 the worm falls 15 pixels
    // before it reaches 8; ground from row 18 leaves a drop of 7 (row 17
    // free after backing off).
    TestWorld match = jumper();
    match.state.world.water.gravity = 0x10000;
    match.worm(1, 1).entity.block.speed_y = px(4);
    match.solid(0, 18, 64, 64);
    off_ledge(match);
    CHECK(state_of(match) != WormState::BUNGEE);
    CHECK(match.worm(1, 1).block.shots == 0);
}

TEST_CASE("the search backs off at most 5 pixels out of what it hits", "[bungee]") {
    // Ground from row 11: the search hits at 16 and backs off to 11, still
    // in the ground; the drop of 1 pixel is enough with no fall, but the
    // worm cannot go 12 pixels down into the ground.
    TestWorld match = jumper();
    match.state.world.water.gravity = 0x80000;
    match.solid(0, 11, 64, 64);
    off_ledge(match);
    CHECK(match.worm(1, 1).block.bungee_rest_length == ((1 * 0xE0000) >> 4) - 0x320000);
    CHECK(state_of(match) != WormState::BUNGEE);
}

TEST_CASE("a worm that cannot drop 12 pixels takes no bungee", "[bungee]") {
    TestWorld match = jumper();
    match.solid(32, 22, 33, 23);
    off_ledge(match);
    CHECK(state_of(match) != WormState::BUNGEE);
    CHECK(match.worm(1, 1).entity.block.y == px(10));
}

TEST_CASE("from logic version 114 the drop passes through worms", "[bungee]") {
    for (const auto& [version, dropped] : {std::pair{114, true}, std::pair{113, false}}) {
        TestWorld match = jumper(version);
        match.place_worm(2, 1, 32, 22);
        match.worm(1, 1).entity.block.collides_with = layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::STANDING_WORMS);
        off_ledge(match);
        CHECK((state_of(match) == WormState::BUNGEE) == dropped);
        CHECK(match.worm(1, 1).entity.block.collides_with ==
              (layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::STANDING_WORMS)));
    }
}

TEST_CASE("before logic version 168 the drop holds no physics back", "[bungee]") {
    TestWorld match = jumper(167);
    match.state.data.frame.physics_countdown = 0;
    off_ledge(match);
    CHECK(state_of(match) == WormState::BUNGEE);
    CHECK(match.state.data.frame.physics_countdown == 0);
}

TEST_CASE("only the Bungee in hand during the turn drops", "[bungee]") {
    const auto drops = [](void (*change)(TestWorld&)) {
        TestWorld match = jumper();
        change(match);
        off_ledge(match);
        return state_of(match) == WormState::BUNGEE;
    };
    CHECK(drops([](TestWorld&) {}));
    CHECK_FALSE(drops([](TestWorld& match) { match.worm(1, 1).block.weapon = 0; }));
    CHECK_FALSE(drops([](TestWorld& match) { match.worm(1, 1).block.has_turn = 0; }));
    CHECK_FALSE(drops([](TestWorld& match) { match.worm(1, 1).block.turn_ending = 1; }));
    CHECK_FALSE(drops([](TestWorld& match) { match.state.setup.weapons[BUNGEE].aim_style = AimStyle::AIMED; }));
    CHECK_FALSE(drops(
        [](TestWorld& match) { match.state.setup.weapons[BUNGEE].type = std::to_underlying(InPlaceType::PARACHUTE); }));
}

TEST_CASE("without gravity a worm slower than the release speed stays off the line where WA.exe hangs", "[bungee]") {
    TestWorld match = jumper();
    match.state.world.water.gravity = 0;
    match.worm(1, 1).entity.block.speed_y = Fixed::from_raw(0x7FFFF);
    off_ledge(match);
    CHECK(match.state.deviations.taken == std::vector{Deviation::BUNGEE_NEVER_RELEASED});
    CHECK(state_of(match) != WormState::BUNGEE);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("without gravity a worm at the release speed drops after a frame's fall", "[bungee]") {
    TestWorld match = jumper();
    match.state.world.water.gravity = 0;
    match.worm(1, 1).entity.block.speed_y = px(8);
    off_ledge(match);
    CHECK(state_of(match) == WormState::BUNGEE);
    CHECK(match.state.deviations.taken.empty());
}

TEST_CASE("under a negative gravity the worm's speed wraps round to the release speed as WA.exe counts it",
          "[bungee]") {
    // Slowing by a pixel a frame from rest, the speed passes -32768 pixels in
    // the 32769th frame and wraps round past 9: a fall that wraps negative,
    // which any drop beats.
    TestWorld match = jumper();
    match.state.world.water.gravity = -0x10000;
    off_ledge(match);
    CHECK(state_of(match) == WormState::BUNGEE);
    CHECK(match.state.deviations.taken.empty());
}

namespace {

// Worm 1 on the bungee, hanging `length` pixels below (32, 10).
TestWorld hanging(std::int32_t length) {
    TestWorld match = jumper();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::BUNGEE);
    worm.entity.block.y = px(10 + length);
    REQUIRE(attach_line(match.state, worm.entity, px(32).raw(), px(10).raw(), px(length).raw(), 0x8000));
    return match;
}

void tick(TestWorld& match) {
    as_worm(match, [](Worm& worm, MatchDelivery& delivery) { tick_bungee(worm, delivery); });
}

}  // namespace

TEST_CASE("on the bungee the line stretches toward its rest length and is damped", "[bungee]") {
    TestWorld match = hanging(20);
    WormBlock& block = match.worm(1, 1).block;
    block.bungee_rest_length = px(50).raw();
    tick(match);
    // (50 - 20) px / 300, then damped by 65208 / 65536.
    const std::int32_t pulled = px(30).raw() / 300;
    CHECK(block.bungee_stretch == static_cast<std::int32_t>((static_cast<std::int64_t>(pulled) * 65208) >> 16));
    CHECK(match.worm(1, 1).entity.block.arc_phase == px(20).raw() + pulled);
    CHECK(state_of(match) == WormState::BUNGEE);
}

TEST_CASE("the stretch is held to 4 pixels a frame each way", "[bungee]") {
    for (const auto& [start, held] : {std::pair{0x100000, 0x40000}, std::pair{-0x100000, -0x40000}}) {
        TestWorld match = hanging(20);
        WormBlock& block = match.worm(1, 1).block;
        block.bungee_rest_length = px(20).raw();
        block.bungee_stretch = start;
        tick(match);
        CHECK(match.worm(1, 1).entity.block.arc_phase == px(20).raw() + held);
    }
}

TEST_CASE("a stretch the worm cannot follow springs back", "[bungee]") {
    // The ground two pixels below the worm stops the line growing.
    TestWorld match = hanging(20);
    match.solid(0, 32, 64, 64);
    WormBlock& block = match.worm(1, 1).block;
    block.bungee_rest_length = px(20).raw();
    block.bungee_stretch = 0x40000;
    tick(match);
    const std::int32_t sprung = (0x40000 * -3) / 5;
    CHECK(block.bungee_stretch == static_cast<std::int32_t>((static_cast<std::int64_t>(sprung) * 65208) >> 16));
    CHECK(match.worm(1, 1).entity.block.arc_phase == px(20).raw());
}

TEST_CASE("under the plain rules the worm lets go of the bungee once its turn is over", "[bungee]") {
    for (const auto& [rules, has_turn, ending, lets_go] : {std::tuple{0, 1u, 0u, false}, std::tuple{0, 0u, 0u, true},
                                                           std::tuple{0, 1u, 1u, true}, std::tuple{1, 0u, 0u, false}}) {
        TestWorld match = hanging(20);
        match.state.setup.control_rules = static_cast<std::uint8_t>(rules);
        WormBlock& block = match.worm(1, 1).block;
        block.bungee_rest_length = px(20).raw();
        block.has_turn = has_turn;
        block.turn_ending = ending;
        tick(match);
        CHECK((state_of(match) == WormState::IDLE) == lets_go);
    }
}

TEST_CASE("on the bungee the walking keys swing the worm and up and down pull its stretch", "[bungee]") {
    struct Case {
        std::uint32_t left, right, up, down;
        std::int32_t push, stretch;
        std::int32_t thrusting;
    };

    for (const Case test : {Case{1, 0, 0, 0, -3276, 0, 1}, Case{0, 1, 0, 0, 3276, 0, 1}, Case{0, 0, 1, 0, 0, -3276, 0},
                            Case{0, 0, 0, 1, 0, 3276, 0}, Case{0, 0, 1, 1, 0, -3276, 0}}) {
        TestWorld match = hanging(20);
        Worm& worm = match.worm(1, 1);
        worm.block.left_held = test.left;
        worm.block.right_held = test.right;
        worm.block.up_held = test.up;
        worm.block.down_held = test.down;
        worm.block.thrusting = 7;
        as_worm(match, [](Worm& hung, MatchDelivery& delivery) { bungee_keys(hung, delivery); });
        CHECK(worm.entity.block.speed_x == Fixed::from_raw(test.push));
        CHECK(worm.block.bungee_stretch == test.stretch);
        CHECK(worm.block.thrusting == test.thrusting);
    }
}

TEST_CASE("on the bungee the body hangs and turns with the line", "[bungee]") {
    TestWorld match = hanging(20);
    Worm& worm = match.worm(1, 1);
    worm.animation.glyph = 5;

    // A still sprite, which takes the value set on it.
    for (auto& timing : match.state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0, .wraps = 0, .divisor = 1};
    }

    as_worm(match, [&](Worm& hung, MatchDelivery&) { enter_bungee(hung, match.state); });
    CHECK(worm.animation.glyph == 0x1000092);
    worm.animation.divisor = 1;
    worm.entity.block.angle = 0x2000;
    worm.block.facing = -1;
    worm.block.bungee_rest_length = px(20).raw();
    tick(match);
    CHECK(worm.animation.value == 0xE000 + 34304);
}

TEST_CASE("under the control rules from 3 and 8 the drop also meets swinging and jumping worms", "[bungee]") {
    // A worm in layer 5 or 4 at row 22: the search hits it at 22 and backs
    // off to 21, a drop of 11 pixels; otherwise it falls to the water.
    for (const auto& [rules, layer, met] :
         {std::tuple{3, Layer::SWINGING_WORMS, true}, std::tuple{2, Layer::SWINGING_WORMS, false},
          std::tuple{8, Layer::JUMPING_WORMS, true}, std::tuple{7, Layer::JUMPING_WORMS, false}}) {
        TestWorld match = jumper();
        match.state.setup.control_rules = static_cast<std::uint8_t>(rules);
        EntityBlock& other = match.place_worm(2, 1, 32, 22);
        match.state.world.layers[2].empty_slot(match.worm_id(2, 1));
        other.layer = layer;
        match.state.world.layers[std::to_underlying(layer)].append(match.worm_id(2, 1));
        off_ledge(match);
        const std::int32_t drop = met ? 11 : 50;
        CHECK(match.worm(1, 1).block.bungee_rest_length == ((drop * 0xE0000) >> 4) - 0x320000);
    }
}

TEST_CASE("a worm dropping on the Bungee has its team call out", "[bungee]") {
    TestWorld match = jumper();
    match.solid(0, 40, 64, 64);
    off_ledge(match);
    const auto queued = match.events.told<SoundQueued>();
    const wh::ids::Sound line = wh::ids::SpeechLine{.team = 1, .line = wh::ids::SpeechCategory::BUNGEE};
    REQUIRE_FALSE(queued.empty());
    CHECK(queued[0].sound == line);
    CHECK(queued[0].priority == 3);
    CHECK(queued[0].source.object == match.worm_id(1, 1));
}
