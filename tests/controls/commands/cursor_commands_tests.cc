// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
using wh::controls::testing::words;
namespace sim = wh::sim;
namespace math = wh::math;
using Ids = std::vector<sim::MessageId>;
using Words = std::vector<std::int32_t>;

namespace {

constexpr std::int32_t PIXEL = 0x10000;
constexpr auto AIRSTRIKE = std::to_underlying(sim::Weapon::AIR_STRIKE);
constexpr std::int32_t UPRIGHT = 3;  // a target handle with an upright picture

// A team at its turn aiming the air strike with the cursor at (100, 50), on
// a map 0..1000 wide with water at 900.
InputMatch aiming() {
    InputMatch match;
    match.state.setup.map_left = math::Fixed::from_int(0);
    match.state.setup.map_right = math::Fixed::from_int(1000);
    match.state.data.frame.water_level = 900;
    match.state.setup.has_border = true;
    match.start_turn();
    match.team(1).block.weapon = sim::Weapon::AIR_STRIKE;
    match.team(1).transient.weapon_traits.aims_at_point = 1;
    match.team(1).transient.weapon_traits.uses_cursor = 1;
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    // The cursor's first place is sent once.
    const std::vector<sim::Command> first = match.produce();
    REQUIRE(first.size() == 1);
    CHECK(words(first[0]) == Words{1, 100, 50});
    return match;
}

std::vector<sim::Command> click(InputMatch& match) {
    match.button(MouseButton::LEFT, true);
    const std::vector<sim::Command> commands = match.produce();
    match.button(MouseButton::LEFT, false);
    // A read that sees the button up lets the next click count.
    static_cast<void>(match.produce());
    return commands;
}

}  // namespace

TEST_CASE("the pointer moves the cursor by whole pixels and sends where it is") {
    InputMatch match = aiming();
    CHECK(match.produce().empty());
    match.move(3, -4);
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].id == sim::MessageId::AIM_POSITION);
    CHECK(words(commands[0]) == Words{1, 103, 46});
    // The motion is taken.
    CHECK(match.produce().empty());
}

TEST_CASE("the middle button and Shift each move the cursor four times as far") {
    InputMatch match = aiming();
    match.button(MouseButton::MIDDLE, true);
    match.move(1, 0);
    CHECK(words(match.produce().at(0)) == Words{1, 104, 50});
    match.key(Key::LEFT_SHIFT, true);
    match.move(1, 0);
    CHECK(words(match.produce().at(0)) == Words{1, 120, 50});
}

TEST_CASE("a cursor the match moved is sent again") {
    InputMatch match = aiming();
    match.input.on_event(sim::CursorPlaced{.team = 1, .x = 7 * PIXEL, .y = 8 * PIXEL});
    CHECK(words(match.produce().at(0)) == Words{1, 7, 8});
}

TEST_CASE("the cursor stays on the map: from logic version 31 four pixels past its sides and two above the water") {
    InputMatch match = aiming();
    match.move(-500, 2000);
    CHECK(words(match.produce().at(0)) == Words{1, -4, 898});
    match.move(-1, 0);
    CHECK(words(match.produce().at(0)) == Words{1, -4, 898});
    match.move(5000, -5000);
    CHECK(words(match.produce().at(0)) == Words{1, 1003, 0});
    match.state.setup.has_border = false;
    match.move(0, -5000);
    CHECK(words(match.produce().at(0)) == Words{1, 1003, -256});
}

TEST_CASE("before logic version 31 the cursor stays within the map and 24 above the water") {
    InputMatch match = aiming();
    match.state.settings.logic_version = 30;
    match.move(-500, 2000);
    CHECK(words(match.produce().at(0)) == Words{1, 0, 876});
    match.move(5000, 0);
    CHECK(words(match.produce().at(0)) == Words{1, 992, 876});
}

TEST_CASE("the cursor's move stops at the ends of 32 bits") {
    InputMatch match = aiming();
    match.state.setup.map_left = math::Fixed::from_raw(std::numeric_limits<std::int32_t>::min() + 4 * PIXEL);
    match.state.setup.map_right = math::Fixed::from_raw(std::numeric_limits<std::int32_t>::max() - 4 * PIXEL);
    match.state.data.frame.water_level = 0x7FFF;
    match.state.setup.has_border = false;
    match.input.cursor().x = std::numeric_limits<std::int32_t>::max() - 5;
    match.move(1, 0);
    static_cast<void>(match.produce());
    // Held at the top, then kept within four pixels less one of the side.
    CHECK(match.input.cursor().x == std::numeric_limits<std::int32_t>::max() - 1);
    match.input.cursor().x = std::numeric_limits<std::int32_t>::min() + 5;
    match.move(-1, 0);
    static_cast<void>(match.produce());
    CHECK(match.input.cursor().x == std::numeric_limits<std::int32_t>::min());
}

TEST_CASE("a click sends the target and fires a weapon aimed with the cursor") {
    InputMatch match = aiming();
    match.set_state(sim::WormState::AIMING);
    match.team(1).unhashed.cursor_way = -1;
    match.team(1).unhashed.target_handle = 3;
    const std::vector<sim::Command> commands = click(match);
    REQUIRE(commands.size() == 2);
    CHECK(commands[0].id == sim::MessageId::SET_TARGET);
    // Word 2 packs x low and y high.
    CHECK(words(commands[0]) == Words{1, 1, 100 | (50 << 16), -1, 3});
    CHECK(commands[1].id == sim::MessageId::FIRE);
    // The click is taken: held, it does nothing more.
    match.button(MouseButton::LEFT, true);
    CHECK(match.produce().size() == 2);
    CHECK(match.produce().empty());
}

TEST_CASE("a click fires in the states that keep a weapon, and launches a flying super weapon") {
    InputMatch match = aiming();
    SECTION("the jet pack") {
        match.set_state(sim::WormState::JET_PACK);
        CHECK(click(match).back().id == sim::MessageId::FIRE);
    }

    SECTION("the rope") {
        match.set_state(sim::WormState::NINJA_ROPE);
        CHECK(click(match).back().id == sim::MessageId::FIRE);
    }

    SECTION("waiting to be placed") {
        match.worm().entity.block.state = std::to_underlying(sim::WormState::AWAITING_SPAWN);
        CHECK(click(match).back().id == sim::MessageId::FIRE);
    }

    SECTION("walking") {
        match.set_state(sim::WormState::WALKING);
        CHECK(click(match).size() == 1);
    }

    SECTION("falling") {
        match.set_state(sim::WormState::FALLING);
        CHECK(click(match).size() == 1);
    }

    SECTION("flung, without super weapons") {
        match.set_state(sim::WormState::KNOCKED);
        CHECK(click(match).size() == 1);
    }

    SECTION("flung, with super weapons from logic version 385") {
        match.set_state(sim::WormState::KNOCKED);
        match.state.settings.super_weapons = sim::SuperWeapons::ON;
        CHECK(click(match).back().id == sim::MessageId::JUMP);
        match.state.settings.logic_version = 384;
        CHECK(click(match).size() == 1);
    }

    SECTION("a weapon only aimed with the cursor") {
        match.team(1).transient.weapon_traits.uses_cursor = 0;
        match.set_state(sim::WormState::AIMING);
        CHECK(click(match).size() == 1);
    }
}

TEST_CASE("a girder tested against the landscape before logic version -1 is not ported") {
    InputMatch match = aiming();
    match.team(1).block.weapon = sim::Weapon::GIRDER;
    match.state.settings.logic_version = -2;
    match.button(MouseButton::LEFT, true);
    CHECK(match.produce().empty());
    CHECK(match.input.unported().size() == 1);
}

TEST_CASE("the Teleport's click moves the cursor to where the worm fits and asks the engine to probe there") {
    InputMatch match = aiming();
    match.team(1).block.weapon = sim::Weapon::TELEPORT;
    match.team(1).unhashed.target_handle = 3;
    match.state.data.frame.lowest_spawn_y = 800;
    static_cast<void>(match.input.take_probes());
    SECTION("the cursor's pixel") {
        const std::vector<sim::Command> commands = click(match);
        REQUIRE_FALSE(commands.empty());
        CHECK(commands[0].id == sim::MessageId::SET_TARGET);
        CHECK(words(commands[0]) == Words{1, 1, 100 | (50 << 16), 0, 3});
        CHECK(match.input.take_probes() ==
              std::vector{sim::PlacementProbe{
                  .worm = match.worm_id(), .x = math::Fixed::from_int(100), .y = math::Fixed::from_int(50)}});
    }

    SECTION("out of a bordered map's top rows") {
        match.move(0, -48);
        static_cast<void>(match.produce());
        match.button(MouseButton::LEFT, true);
        const std::vector<sim::Command> commands = match.produce();
        REQUIRE_FALSE(commands.empty());
        CHECK(words(commands[0]) == Words{1, 1, 100 | (8 << 16), 0, 3});
        // The cursor stays where the worm went, so it is sent again.
        match.button(MouseButton::LEFT, false);
        CHECK(words(match.produce().at(0)) == Words{1, 100, 8});
    }
}

TEST_CASE("a Teleport's click where the worm fits nowhere targets the cursor from logic version 2") {
    InputMatch match = aiming();
    match.team(1).block.weapon = sim::Weapon::TELEPORT;
    // Below the lowest place a worm may be put.
    match.state.data.frame.lowest_spawn_y = 50;
    match.state.settings.logic_version = 2;
    CHECK(words(click(match).at(0)) == Words{1, 1, 100 | (50 << 16), 0, 0});
    CHECK(match.input.unported().empty());
    match.state.settings.logic_version = 1;
    match.button(MouseButton::LEFT, true);
    CHECK(match.produce().empty());
    CHECK(match.input.unported().size() == 1);
}

TEST_CASE("a girder's target is sent from logic version -1; without its picture its cursor is not kept") {
    InputMatch match = aiming();
    match.team(1).block.weapon = sim::Weapon::GIRDER;
    match.state.settings.logic_version = -1;
    CHECK(click(match).front().id == sim::MessageId::SET_TARGET);
    match.move(1, 1);
    static_cast<void>(match.produce());
    CHECK(match.input.unported().size() == 1);
}

TEST_CASE("the girder's cursor moves only where its picture fits on the map") {
    InputMatch match = aiming();
    match.state.setup.map_width = 1000;
    match.state.setup.map_height = 600;
    match.state.setup.target_images[UPRIGHT] = sim::CollisionMask{.width = 20, .height = 70, .stride = 0, .rows = {}};
    match.team(1).unhashed.target_handle = UPRIGHT;
    SECTION("the Girder") { match.team(1).block.weapon = sim::Weapon::GIRDER; }
    SECTION("the Bridge kit") { match.team(1).block.weapon = sim::Weapon::BRIDGEKIT; }
    // 40 up would put the picture's top 25 above the map's: the cursor stops
    // half the picture below it.
    match.move(0, -40);
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 1);
    CHECK(words(commands[0]) == Words{1, 100, 35});
    CHECK(match.input.unported().empty());
}

TEST_CASE("a choice of the Girder moves this machine's cursor to the limits it found") {
    InputMatch match = aiming();
    match.input.on_event(sim::CursorKeptInView{.team = 1,
                                               .width = 20,
                                               .height = 70,
                                               .map_width = 1000,
                                               .map_height = 600,
                                               .left = 0,
                                               .top = 40,
                                               .right = 1000,
                                               .bottom = 600,
                                               .reach = 0,
                                               .worm_x = 0,
                                               .worm_y = 0,
                                               .reach_from_corner = false});
    // The picture's top, 15, goes down to 40.
    CHECK(words(match.produce().at(0)) == Words{1, 100, 75});
}

TEST_CASE("the arrows turn a weapon aimed with a direction") {
    InputMatch match = aiming();
    match.team(1).transient.weapon_traits.aims_with_direction = 1;
    match.key(Key::LEFT, true);
    CHECK(words(match.produce().at(0)) == Words{1, -1});
    match.key(Key::LEFT, false);
    match.key(Key::RIGHT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 1});
    match.key(Key::RIGHT, false);
    match.key(Key::UP, true);
    CHECK(match.produce().empty());
}

TEST_CASE("the arrows turn the girder through its 18 shapes, and 0 once a limited shot is fired") {
    InputMatch match = aiming();
    match.team(1).block.weapon = sim::Weapon::GIRDER;
    match.team(1).unhashed.target_handle = 1;
    match.key(Key::LEFT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 18});
    match.key(Key::LEFT, false);
    match.team(1).unhashed.target_handle = 18;
    match.key(Key::RIGHT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 1});
    match.key(Key::RIGHT, false);
    // A shot limit before the first shot keeps shape 0 out.
    match.worm().block.shot_limit = 2;
    match.key(Key::RIGHT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 1});
    match.key(Key::RIGHT, false);
    match.team(1).block.weapon = sim::Weapon::BRIDGEKIT;
    match.worm().block.shots = 1;
    match.key(Key::RIGHT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 0});
    match.key(Key::RIGHT, false);
    match.team(1).unhashed.target_handle = 1;
    match.key(Key::LEFT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 0});
    match.key(Key::LEFT, false);
    match.team(1).unhashed.target_handle = 5;
    match.key(Key::LEFT, true);
    match.key(Key::RIGHT, true);
    const std::vector<sim::Command> both = match.produce();
    REQUIRE(both.size() == 2);
    CHECK(words(both[0]) == Words{1, 4});
    CHECK(words(both[1]) == Words{1, 5});
    match.worm().block.shot_limit = 0;
    match.key(Key::LEFT, false);
    match.key(Key::RIGHT, false);
    match.team(1).unhashed.target_handle = 0;
    match.key(Key::LEFT, true);
    CHECK(words(match.produce().at(0)) == Words{1, 18});
}

TEST_CASE("a Teleport aimed without a direction fires once the worm waits to be placed") {
    InputMatch match = aiming();
    match.input.on_event(sim::CursorPlaced{.team = 1, .x = 30 * PIXEL, .y = 40 * PIXEL, .place_when_ready = true});
    CHECK(match.produce().at(0).id == sim::MessageId::AIM_POSITION);
    match.set_state(sim::WormState::AWAITING_SPAWN);
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 2);
    CHECK(words(commands[0]) == Words{1, 1, 30 | (40 << 16), 1, 1});
    CHECK(commands[1].id == sim::MessageId::FIRE);
}

TEST_CASE("with the keyboard's place below another, the keys are left and the pointer still moves the cursor") {
    InputMatch match = aiming();
    match.team(1).transient.weapon_traits.aims_with_direction = 1;
    static_cast<void>(match.input.focus().keyboard.acquire(3));
    match.key(Key::LEFT, true);
    match.move(1, 0);
    CHECK(match.produce_ids() == Ids{sim::MessageId::AIM_POSITION});
}

TEST_CASE("with the pointer's place below another, the motion is taken and nothing sent") {
    InputMatch match = aiming();
    FocusHandle panel = match.input.focus().pointer.acquire(4);
    match.move(1, 0);
    CHECK(match.produce().empty());
    match.input.focus().pointer.release(panel);
    CHECK(match.produce().empty());
}

TEST_CASE("the cursor waits for the turn's place on top and a worm that can act") {
    InputMatch match = aiming();
    match.move(1, 0);
    SECTION("the turn running") { match.record().turn_running = 1; }
    SECTION("a worm outside the records") { match.team(1).block.worm = 9; }
    SECTION("the turn's place below another") { static_cast<void>(match.input.focus().turn.acquire(3)); }
    SECTION("the turn's place given up") {
        FocusHandle turn = match.input.team(1).turn;
        match.input.focus().turn.release(turn);
        match.input.team(1).turn = turn;
    }

    SECTION("the keyboard's place given up") { match.input.focus().keyboard.release(match.input.team(1).keyboard); }
    SECTION("the pointer's place given up") { match.input.focus().pointer.release(match.input.team(1).pointer); }
    CHECK(match.produce().empty());
}

TEST_CASE("the cursor over a team without its worm is not ported") {
    InputMatch match = aiming();
    match.team(1).block.worm = 2;
    CHECK(match.produce().empty());
    CHECK(match.input.unported().size() == 1);
}

TEST_CASE("a click while the team may choose re-selects a weapon aimed at a point") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.weapon = sim::Weapon::AIR_STRIKE;
    match.team(1).transient.weapon_traits.aims_at_point = 1;
    std::vector<sim::Command> commands = click(match);
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].id == sim::MessageId::SELECT_WEAPON);
    CHECK(words(commands[0]) == Words{1, 1, AIRSTRIKE, 1});
    match.team(1).transient.weapon_traits = {.aims_with_direction = 1};
    CHECK(click(match).size() == 1);
    CHECK(match.produce().empty());
}

TEST_CASE("a click re-selects nothing without a weapon aimed at a point, or the choice closed") {
    InputMatch match;
    match.start_turn();
    match.team(1).block.weapon = sim::Weapon::AIR_STRIKE;
    SECTION("traits") {}
    SECTION("no weapon") {
        match.team(1).transient.weapon_traits.aims_at_point = 1;
        match.team(1).block.weapon = sim::Weapon::NONE;
    }

    SECTION("the choice closed") {
        match.team(1).transient.weapon_traits.aims_at_point = 1;
        match.team(1).block.weapon_choice_open = 0;
    }

    CHECK(click(match).empty());
}

TEST_CASE("the produce's cursor clamp wraps the water's line as WA.exe's subtract and shift") {
    const bool wide = GENERATE(true, false);
    InputMatch match;
    match.state.settings.logic_version = wide ? InputMatch::VERSION : 0;
    match.state.data.frame.water_level = std::numeric_limits<std::int32_t>::min();
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    match.move(0, 1);
    static_cast<void>(match.produce());
    // 0x80000000 - 2 is 0x7FFFFFFE, << 16 is -2 pixels; - 24 gives -24.
    CHECK(match.input.cursor().y == (wide ? -2 : -24) * PIXEL);
}
