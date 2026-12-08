// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/commands/weapon_keys.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/sim/messages/weapon_choice.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
namespace sim = wh::sim;
using Ids = std::vector<sim::MessageId>;

namespace {

constexpr auto BAZOOKA = sim::Weapon::BAZOOKA;
constexpr auto HOMING = sim::Weapon::HOMING_MISSILE;
constexpr auto MORTAR = sim::Weapon::MORTAR;

// A team at its turn whose function key 1 cycles the bazooka, the homing
// missile and the mortar, all in stock.
InputMatch group_match() {
    InputMatch match;
    match.start_turn();

    for (const auto kind : {BAZOOKA, HOMING, MORTAR}) {
        match.state.setup.weapons[static_cast<std::size_t>(kind)].hotkey_group = 1;
        match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(kind)] = 1;
    }

    return match;
}

std::optional<sim::Weapon> chosen(InputMatch& match) {
    match.key(Key::F1, false);
    match.key(Key::F1, true);
    const std::vector<sim::Command> commands = match.produce();
    if (commands.size() != 1 || commands[0].id != sim::MessageId::SELECT_WEAPON) {
        return std::nullopt;
    }

    CHECK(testing::words(commands[0]) == std::vector<std::int32_t>{1, 1, commands[0].payload[2], 1});
    return sim::weapon_kind(commands[0].payload[2]);
}

}  // namespace

TEST_CASE("a group's key goes on from the weapon held to the group's next the team can use, the first after the last") {
    InputMatch match = group_match();
    CHECK(group_key_pick(match.state, 1, 1, BAZOOKA) == HOMING);
    CHECK(group_key_pick(match.state, 1, 1, MORTAR) == BAZOOKA);
    // Holding none of the group, its first.
    CHECK(group_key_pick(match.state, 1, 1, sim::Weapon::NONE) == BAZOOKA);
    // A kind out of stock is passed over.
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(HOMING)] = 0;
    CHECK(group_key_pick(match.state, 1, 1, BAZOOKA) == MORTAR);
    // A group the team has nothing of picks nothing.
    CHECK(group_key_pick(match.state, 1, 2, BAZOOKA) == sim::Weapon::NONE);
}

namespace {

void fuse_traits(InputMatch& match) { match.team(1).transient.weapon_traits.shows_fuse = 1; }

// A match whose player has the defaults, a gamepad among them.
InputMatch gamepad_match() {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.start_turn();
    return match;
}

// The setting the gamepad's button sent, a press and a release.
std::vector<std::int32_t> gamepad_values(InputMatch& match, Control control) {
    const auto set = [&match, control](bool down) {
        if (control.kind() == ControlKind::GAMEPAD_BUTTON) {
            static_cast<void>(match.devices.apply(
                GamepadButtonEvent{.button = static_cast<GamepadButton>(control.code()), .down = down}));
        } else {
            static_cast<void>(
                match.devices.apply(GamepadAxisEvent{.axis = static_cast<GamepadAxis>(control.code()),
                                                     .value = down ? std::int16_t{32767} : std::int16_t{0}}));
        }
    };
    set(true);
    std::vector<std::int32_t> result;

    for (const sim::Command& command : match.produce()) {
        result.push_back(command.payload[2]);
    }

    set(false);
    return result;
}

std::vector<std::int32_t> values(InputMatch& match, Key key) {
    match.key(key, true);
    std::vector<std::int32_t> result;

    for (const sim::Command& command : match.produce()) {
        result.push_back(command.payload[2]);
    }

    match.key(key, false);
    return result;
}

}  // namespace

TEST_CASE("a function key cycles its group's weapons from the one in hand") {
    InputMatch match = group_match();
    CHECK(chosen(match) == BAZOOKA);
    match.team(1).block.weapon = sim::Weapon::BAZOOKA;
    CHECK(chosen(match) == HOMING);
    match.team(1).block.weapon = sim::Weapon::MORTAR;
    CHECK(chosen(match) == BAZOOKA);
}

TEST_CASE("a group skips weapons out of stock, held back, past the utilities, and is silent when empty") {
    InputMatch match = group_match();
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(BAZOOKA)] = 0;
    match.state.data.teams.inventories[0].flags[static_cast<std::size_t>(HOMING)] = 1;
    // Kinds from 67 are the stock's retreat and sudden-death amounts.
    constexpr std::int32_t UTILITY = 67;
    match.state.setup.weapons[static_cast<std::size_t>(UTILITY)].hotkey_group = 1;
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(UTILITY)] = 1;
    // A weapon of another group.
    const auto grenade = std::to_underlying(sim::Weapon::GRENADE);
    match.state.setup.weapons[static_cast<std::size_t>(grenade)].hotkey_group = 2;
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(grenade)] = 1;
    CHECK(chosen(match) == MORTAR);
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(MORTAR)] = 0;
    CHECK(chosen(match) == std::nullopt);
}

TEST_CASE("no weapon is chosen while ammo is owed, the turn runs, a shot walks or a detonator is out") {
    InputMatch match = group_match();
    SECTION("ammo owed") { match.team(1).block.ammo_owed = 1; }
    SECTION("the turn running") { match.record().turn_running = 1; }
    SECTION("a detonator") { match.team(1).block.detonators_out = 1; }
    CHECK(chosen(match) == std::nullopt);
}

TEST_CASE("the weapon keys wait for the weapon choice") {
    InputMatch match = group_match();
    match.team(1).block.weapon_choice_open = 0;
    CHECK(chosen(match) == std::nullopt);
}

TEST_CASE("the digits set the fuse, 1 to 5 seconds") {
    InputMatch match;
    match.start_turn();
    fuse_traits(match);
    CHECK(values(match, Key::DIGIT_1) == std::vector<std::int32_t>{0});
    CHECK(values(match, Key::DIGIT_5) == std::vector<std::int32_t>{4});
    CHECK(values(match, Key::DIGIT_6).empty());
    CHECK(values(match, Key::DIGIT_0).empty());
}

TEST_CASE("long fuses run to 9 seconds, and from 0 under emulation bucket 27") {
    InputMatch match;
    match.start_turn();
    fuse_traits(match);
    match.state.settings.long_fuses = true;
    CHECK(values(match, Key::DIGIT_9) == std::vector<std::int32_t>{8});
    CHECK(values(match, Key::DIGIT_0).empty());
    match.state.settings.emulation_bucket = 27;
    CHECK(values(match, Key::DIGIT_0) == std::vector<std::int32_t>{-1});
}

TEST_CASE("the digits set a count, to 5, or 9 and 10 with long fuses") {
    InputMatch match;
    match.start_turn();
    match.team(1).transient.weapon_traits.aims_at_target = 1;
    CHECK(values(match, Key::DIGIT_1) == std::vector<std::int32_t>{1});
    CHECK(values(match, Key::DIGIT_6).empty());
    match.state.settings.long_fuses = true;
    CHECK(values(match, Key::DIGIT_9) == std::vector<std::int32_t>{9});
    CHECK(values(match, Key::DIGIT_0).empty());
    match.state.settings.emulation_bucket = 27;
    CHECK(values(match, Key::DIGIT_0) == std::vector<std::int32_t>{10});
}

TEST_CASE("minus and plus set the bounce") {
    InputMatch match;
    match.start_turn();
    CHECK(values(match, Key::MINUS).empty());
    match.team(1).transient.weapon_traits.shows_bounce = 1;
    CHECK(values(match, Key::MINUS) == std::vector<std::int32_t>{0});
    CHECK(values(match, Key::EQUALS) == std::vector<std::int32_t>{1});
    CHECK(values(match, Key::A).empty());
}

TEST_CASE("a gamepad's button steps the fuse on from the worm's, back to the first after the last") {
    InputMatch match = gamepad_match();
    fuse_traits(match);
    match.worm().block.fuse_setting = 2;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{3});
    match.worm().block.fuse_setting = 4;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{0});
    // A fuse no key gives starts over, past the last or before the first
    // (the 0 key's -1, kept as 0xFF, where short fuses start at 1 second).
    match.worm().block.fuse_setting = 7;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{0});
    match.worm().block.fuse_setting = 0xFF;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{0});
    // Long fuses from 0 seconds: the 0 key's -1, kept as 0xFF, steps to 0.
    match.state.settings.long_fuses = true;
    match.state.settings.emulation_bucket = 32;
    match.worm().block.fuse_setting = 8;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{-1});
    match.worm().block.fuse_setting = 0xFF;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{0});
}

TEST_CASE("a gamepad's button steps the count on, to 5 or with long fuses to 10") {
    InputMatch match = gamepad_match();
    match.team(1).transient.weapon_traits.aims_at_target = 1;
    match.worm().block.count_setting = 1;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{2});
    match.worm().block.count_setting = 5;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{1});
    // A count no key gives starts at 1.
    match.worm().block.count_setting = 0;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{1});
    match.state.settings.long_fuses = true;
    match.state.settings.emulation_bucket = 27;
    match.worm().block.count_setting = 9;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP) == std::vector<std::int32_t>{10});
}

TEST_CASE("a gamepad's button turns the bounce over") {
    InputMatch match = gamepad_match();
    const Control button = GamepadButton::DPAD_DOWN;
    CHECK(gamepad_values(match, button).empty());
    match.team(1).transient.weapon_traits.shows_bounce = 1;
    match.worm().block.bounce_setting = sim::Bounce::LOW;
    CHECK(gamepad_values(match, button) == std::vector<std::int32_t>{1});
    match.worm().block.bounce_setting = sim::Bounce::HIGH;
    CHECK(gamepad_values(match, button) == std::vector<std::int32_t>{0});
}

TEST_CASE("the steps need the team's worm, and a weapon that takes them") {
    InputMatch match = gamepad_match();
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP).empty());
    fuse_traits(match);
    match.team(1).transient.weapon_traits.shows_bounce = 1;
    // No worm registered as the team's.
    match.worm().keys.first = 0;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP).empty());
    CHECK(gamepad_values(match, GamepadButton::DPAD_DOWN).empty());
    match.team(1).transient.weapon_traits.shows_fuse = 0;
    match.team(1).transient.weapon_traits.aims_at_target = 1;
    CHECK(gamepad_values(match, GamepadButton::DPAD_UP).empty());
}
