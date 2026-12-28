// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/profile/default_bindings.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
using wh::controls::testing::words;
namespace sim = wh::sim;
using Ids = std::vector<sim::MessageId>;

namespace {

constexpr std::int32_t PIXEL = 0x10000;
constexpr auto BAZOOKA = std::to_underlying(sim::Weapon::BAZOOKA);
constexpr auto GRENADE = std::to_underlying(sim::Weapon::GRENADE);

void stock(InputMatch& match, std::int32_t kind, std::int32_t group, std::int32_t alliance = 0) {
    match.state.setup.weapons[static_cast<std::size_t>(kind)].hotkey_group = group;
    match.state.data.teams.inventories[static_cast<std::size_t>(alliance)].counts[static_cast<std::size_t>(kind)] = 1;
}

// A click of the button: down for a produce, then up for a frame.
std::vector<sim::Command> click(InputMatch& match, MouseButton button) {
    match.button(button, true);
    match.input.frame(match.state, match.devices, {});
    std::vector<sim::Command> commands = match.produce();
    match.button(button, false);
    match.input.frame(match.state, match.devices, {});
    return commands;
}

// Team 1's turn, its worm able to choose, a bazooka and a grenade in stock.
InputMatch choosing() {
    InputMatch match;
    match.state.data.teams.teams[0].active_worm = 1;
    stock(match, BAZOOKA, 1);
    stock(match, GRENADE, 2);
    match.start_turn();
    return match;
}

// The pointer moved over a cell of the open panel, a frame for the move and
// one to find the weapon there.
void point_at(InputMatch& match, PanelCell cell) {
    const WeaponPanel& panel = match.input.panel();
    const auto middle = panel.cell_center(cell);
    match.move((middle[0] >> 16) - (panel.cursor_x() >> 16), (middle[1] >> 16) - (panel.cursor_y() >> 16));
    match.input.frame(match.state, match.devices, {});
    static_cast<void>(match.produce());
    match.input.frame(match.state, match.devices, {});
}

}  // namespace

TEST_CASE("a right click opens the panel for the team at its turn") {
    InputMatch match = choosing();
    CHECK(click(match, MouseButton::RIGHT).empty());
    const WeaponPanel& panel = match.input.panel();
    CHECK(panel.open());
    CHECK(panel.team() == 1);
    CHECK(match.input.focus().pointer.on_top(panel.place()));
    // The frame refreshed it and the team may choose.
    CHECK(panel.may_choose());
    CHECK(panel.grid().row_count == 2);
}

TEST_CASE("a weapon picked from the panel becomes command 51") {
    InputMatch match = choosing();
    static_cast<void>(click(match, MouseButton::RIGHT));
    point_at(match, {.column = 0, .row = 1});
    CHECK(match.input.panel().hovered_weapon() == sim::Weapon::GRENADE);
    const std::vector<sim::Command> commands = click(match, MouseButton::LEFT);
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].id == sim::MessageId::SELECT_WEAPON);
    CHECK(words(commands[0]) == std::vector<std::int32_t>{1, 1, GRENADE, 1});
    CHECK(match.input.take_cues() == std::vector{PanelCue::TAKEN});
    CHECK(match.input.panel_chose());
    match.input.clear_panel_chose();
    CHECK_FALSE(match.input.panel_chose());
    // Chosen, the match closes it.
    match.input.on_event(sim::WeaponChosen{.team = 1, .weapon = sim::Weapon::GRENADE, .announce = 1});
    static_cast<void>(match.produce());
    CHECK_FALSE(match.input.panel().open());
}

TEST_CASE("a click on nothing, or on another alliance's weapon, is refused") {
    InputMatch match = choosing();
    static_cast<void>(click(match, MouseButton::RIGHT));
    point_at(match, {.column = 3, .row = 0});
    static_cast<void>(match.input.take_cues());
    CHECK(click(match, MouseButton::LEFT).empty());
    CHECK(match.input.take_cues() == std::vector{PanelCue::REFUSED});
    // Its worm done, the team may not choose.
    point_at(match, {.column = 0, .row = 0});
    match.team(1).block.worm_done = 1;
    match.input.frame(match.state, match.devices, {});
    static_cast<void>(match.input.take_cues());
    CHECK(click(match, MouseButton::LEFT).empty());
    CHECK(match.input.take_cues() == std::vector{PanelCue::REFUSED});
}

TEST_CASE("the panel closes on a second right click and on the keys that move the worm") {
    InputMatch match = choosing();
    static_cast<void>(click(match, MouseButton::RIGHT));
    SECTION("right click") { static_cast<void>(click(match, MouseButton::RIGHT)); }
    SECTION("a walk key") {
        match.key(Key::LEFT, true);
        static_cast<void>(match.produce());
    }

    CHECK_FALSE(match.input.panel().open());
}

TEST_CASE("the panel stays shut without weapons") {
    InputMatch match;
    match.start_turn();
    static_cast<void>(click(match, MouseButton::RIGHT));
    CHECK_FALSE(match.input.panel().open());
}

TEST_CASE("an open panel with another part's place above it reads nothing") {
    InputMatch match = choosing();
    static_cast<void>(click(match, MouseButton::RIGHT));
    static_cast<void>(match.input.focus().pointer.acquire(5));
    static_cast<void>(click(match, MouseButton::LEFT));
    CHECK(match.input.panel().open());
    CHECK(match.input.take_cues().empty());
}

TEST_CASE("a team that may not choose yet reads the panel in the produce that opens it") {
    InputMatch match = choosing();
    SECTION("ammo owed") { match.team(1).block.ammo_owed = 1; }
    SECTION("the turn running") { match.record().turn_running = 1; }
    SECTION("the choice closed") { match.team(1).block.weapon_choice_open = 0; }
    SECTION("no worm") { match.team(1).block.worm = 0; }
    SECTION("a worm outside the records") { match.team(1).block.worm = 9; }
    // A walk key held closes it at once.
    match.key(Key::LEFT, true);
    match.button(MouseButton::RIGHT, true);
    static_cast<void>(match.produce());
    CHECK_FALSE(match.input.panel().open());
}

TEST_CASE("a team that may choose, logic version 51 and the scheme's walk pause stop at the opening") {
    InputMatch match = choosing();
    SECTION("the team may choose") {}
    SECTION("version 51") {
        match.state.settings.logic_version = 51;
        match.team(1).block.ammo_owed = 1;
    }

    SECTION("the walk pause") {
        match.state.settings.walk_pause = 1;
        match.team(1).block.ammo_owed = 1;
    }

    match.key(Key::LEFT, true);
    match.button(MouseButton::RIGHT, true);
    static_cast<void>(match.produce());
    CHECK(match.input.panel().open());
}

TEST_CASE("before logic version 51 a panel not of its team's own alliance closes") {
    InputMatch match = choosing();
    static_cast<void>(click(match, MouseButton::RIGHT));
    match.state.settings.logic_version = 50;
    match.team(1).block.worm_done = 1;
    match.input.frame(match.state, match.devices, {});
    static_cast<void>(match.produce());
    CHECK_FALSE(match.input.panel().open());
}

TEST_CASE("the alliances' row shows another alliance of the player's") {
    InputMatch match(2);
    match.state.data.teams.teams[0].active_worm = 1;
    match.state.settings.roster[1].player = 0;
    stock(match, BAZOOKA, 1);
    stock(match, GRENADE, 1, 1);
    match.start_turn();
    static_cast<void>(click(match, MouseButton::RIGHT));
    const WeaponPanel& panel = match.input.panel();
    REQUIRE(panel.multiple_alliances());
    match.move(15 + 29 - (panel.cursor_x() >> 16), (panel.height() - 2) - (panel.cursor_y() >> 16));
    match.input.frame(match.state, match.devices, {});
    static_cast<void>(match.produce());
    static_cast<void>(match.input.take_cues());
    // Not while the alliance has no team of the player's.
    match.state.settings.roster[1].player = 3;
    static_cast<void>(click(match, MouseButton::LEFT));
    CHECK(match.input.take_cues().empty());
    CHECK(panel.alliance_index() == 0);
    match.state.settings.roster[1].player = 0;
    static_cast<void>(click(match, MouseButton::LEFT));
    CHECK(match.input.take_cues() == std::vector{PanelCue::TAKEN});
    CHECK(panel.alliance_index() == 1);
    CHECK(panel.grid().cells[0][0] == sim::Weapon::GRENADE);
}

TEST_CASE("a spectator of a recording takes any alliance from the row") {
    InputMatch match(2);
    match.state.settings.plays_recording = true;
    match.state.settings.local_player = 12;
    match.state.settings.logic_version = 51;
    stock(match, BAZOOKA, 1, 1);
    stock(match, GRENADE, 1, 0);
    match.team(1).block.has_turn = 0;
    // The manager's panel.
    static_cast<void>(click(match, MouseButton::RIGHT));
    WeaponPanel& panel = match.input.panel();
    REQUIRE(panel.open());
    REQUIRE(panel.team() == 0);
    panel.move_cursor(15 * PIXEL + 29 * PIXEL, (panel.height() - 2) * PIXEL);
    match.button(MouseButton::LEFT, true);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.take_cues() == std::vector{PanelCue::TAKEN});
    CHECK(panel.alliance_index() == 1);
    // A player watching a recording takes only its own alliances.
    match.state.settings.local_player = 0;
    match.button(MouseButton::LEFT, false);
    match.input.frame(match.state, match.devices, {});
    panel.move_cursor(15 * PIXEL, (panel.height() - 2) * PIXEL);
    match.button(MouseButton::LEFT, true);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.take_cues() == std::vector{PanelCue::TAKEN});
    CHECK(panel.alliance_index() == 0);
}

TEST_CASE("the team may choose from the panel only live, and while its choice is open or its worm waits") {
    InputMatch match = choosing();
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.panel().may_choose());
    // Not while ammunition is owed to it.
    match.team(1).block.ammo_owed = 1;
    match.input.frame(match.state, match.devices, {});
    CHECK_FALSE(match.input.panel().may_choose());
    match.team(1).block.ammo_owed = 0;
    match.team(1).block.weapon_choice_open = 0;
    match.input.frame(match.state, match.devices, {});
    CHECK_FALSE(match.input.panel().may_choose());
    match.set_state(sim::WormState::AWAITING_SPAWN);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.panel().may_choose());
    match.state.settings.plays_recording = true;
    match.input.frame(match.state, match.devices, {});
    CHECK_FALSE(match.input.panel().may_choose());
}

TEST_CASE("between turns the manager opens the panel, unless no alliance has a weapon or no alliance is shown") {
    InputMatch match(2);
    match.team(1).block.has_turn = 0;
    SECTION("weapons") {
        stock(match, BAZOOKA, 1, 1);
        static_cast<void>(click(match, MouseButton::RIGHT));
        CHECK(match.input.panel().open());
        // It chooses nothing.
        match.input.panel().move_cursor(40 * PIXEL, 10 * PIXEL);
        match.input.panel().set_team(match.state, 0);
        static_cast<void>(click(match, MouseButton::LEFT));
        CHECK(match.input.take_cues() == std::vector{PanelCue::REFUSED});
    }

    SECTION("weapons only in an ally's share of an online round") {
        match.state.round_gate.shares[1].emplace()[static_cast<std::size_t>(BAZOOKA)] = 1;
        static_cast<void>(click(match, MouseButton::RIGHT));
        CHECK(match.input.panel().open());
    }

    SECTION("no weapons") {
        static_cast<void>(click(match, MouseButton::RIGHT));
        CHECK_FALSE(match.input.panel().open());
    }

    SECTION("no weapons, the settings saying more alliances than there are stocks") {
        match.state.settings.alliance_count = 9;
        static_cast<void>(click(match, MouseButton::RIGHT));
        CHECK_FALSE(match.input.panel().open());
    }

    SECTION("no alliance") {
        stock(match, BAZOOKA, 1, 1);
        match.input.set_player(7);
        static_cast<void>(click(match, MouseButton::RIGHT));
        CHECK_FALSE(match.input.panel().open());
        CHECK(match.input.take_cues() == std::vector{PanelCue::REFUSED});
    }

    SECTION("the cursor's place above the manager's") {
        stock(match, BAZOOKA, 1, 1);
        static_cast<void>(match.input.focus().pointer.acquire(2));
        static_cast<void>(click(match, MouseButton::RIGHT));
        CHECK_FALSE(match.input.panel().open());
    }
}

TEST_CASE("the turn's start and end, crates and shots refresh the panel; a spectator follows the turn's alliance") {
    InputMatch match(2);
    const WeaponPanel& panel = match.input.panel();
    match.input.settle(match.state, match.devices);
    match.input.frame(match.state, match.devices, {});
    match.input.panel().open_panel(match.input.focus().pointer);
    match.input.frame(match.state, match.devices, {});
    REQUIRE_FALSE(panel.stale());
    match.input.on_event(sim::CrateCollected{.team = 1});
    match.input.settle(match.state, match.devices);
    CHECK(panel.stale());
    match.input.frame(match.state, match.devices, {});
    match.input.on_event(sim::WeaponUsed{.team = 1, .burst_shots = 2, .repeats_pending = 1});
    match.input.settle(match.state, match.devices);
    CHECK(panel.stale());
    match.input.frame(match.state, match.devices, {});
    match.input.on_event(sim::WeaponUsed{.team = 1, .burst_shots = 2});
    match.input.on_event(sim::WeaponUsed{.team = 1, .burst_shots = 1, .repeats_pending = 1});
    match.input.settle(match.state, match.devices);
    CHECK_FALSE(panel.stale());
    // Another machine's team's turn changes nothing; its end refreshes.
    match.input.on_event(sim::TurnStarts{.team = 2});
    match.input.settle(match.state, match.devices);
    CHECK_FALSE(panel.stale());
    match.input.on_event(sim::TurnEnds{.team = 2});
    match.input.settle(match.state, match.devices);
    CHECK(panel.stale());
    // This machine's: the team kept, then cleared.
    match.input.on_event(sim::TurnStarts{.team = 1});
    match.input.settle(match.state, match.devices);
    CHECK(panel.team() == 1);
    match.input.on_event(sim::TurnEnds{.team = 1});
    match.input.settle(match.state, match.devices);
    CHECK(panel.team() == 0);
    // A spectator's panel shows the turn's team's alliance.
    match.input.set_player(12);
    match.input.on_event(sim::TurnStarts{.team = 2});
    match.input.settle(match.state, match.devices);
    CHECK(panel.alliance_index() == 1);
}

TEST_CASE("a choice closes only its own team's open panel, and only a player's choice") {
    InputMatch match = choosing();
    static_cast<void>(click(match, MouseButton::RIGHT));
    sim::Team other{};
    other.block.team = 2;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), other));
    match.input.on_event(sim::WeaponChosen{.team = 2, .weapon = sim::Weapon::GRENADE, .announce = 1});
    match.input.on_event(sim::WeaponChosen{.team = 1, .weapon = sim::Weapon::GRENADE});
    match.input.settle(match.state, match.devices);
    CHECK(match.input.panel().open());
    match.input.panel().close(match.input.focus().pointer);
    match.input.on_event(sim::WeaponChosen{.team = 1, .weapon = sim::Weapon::GRENADE, .announce = 1});
    match.input.settle(match.state, match.devices);
    CHECK_FALSE(match.input.panel().open());
}

TEST_CASE("between steps the cursor follows the pointer, and the step sends where it is") {
    InputMatch match;
    match.state.setup.map_right = wh::math::Fixed::from_int(1000);
    match.start_turn();
    match.team(1).block.weapon = sim::Weapon::AIR_STRIKE;
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    match.move(3, 4);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == 103 * PIXEL);
    CHECK(words(match.produce().at(0)) == std::vector<std::int32_t>{1, 103, 54});
    // Four times as far with the middle button, and again with Shift.
    match.button(MouseButton::MIDDLE, true);
    match.key(Key::LEFT_SHIFT, true);
    match.move(1, 0);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == 119 * PIXEL);
    // Not during an instant replay, nor while a recording plays back.
    match.move(1, 0);
    match.state.transient.sync.replaying = 1;
    match.input.frame(match.state, match.devices, {});
    match.state.transient.sync.replaying = 0;
    match.input.frame(match.state, match.devices, {.plays_back = true});
    CHECK(match.input.cursor().x == 119 * PIXEL);
}

TEST_CASE("the cursor follows the pointer only for this machine's aiming team at its turn") {
    InputMatch match;
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    SECTION("another player's") { match.input.set_player(1); }
    SECTION("an instant replay") { match.state.transient.sync.replaying = 1; }
    SECTION("not its turn") { match.team(1).block.has_turn = 0; }
    SECTION("its worm done") { match.team(1).block.worm_done = 1; }
    SECTION("its shot walking") { match.team(1).block.walking_shots = 1; }
    SECTION("a worm outside the records") { match.team(1).block.worm = 9; }
    SECTION("its turn running") { match.record().turn_running = 1; }
    SECTION("the turn's place below") { static_cast<void>(match.input.focus().turn.acquire(4)); }
    SECTION("the turn's place given up") {
        FocusHandle turn = match.input.team(1).turn;
        match.input.focus().turn.release(turn);
    }

    SECTION("not aiming") { match.input.team(1).aims_with_cursor = false; }
    SECTION("the pointer's place given up") { match.input.focus().pointer.release(match.input.team(1).pointer); }
    SECTION("the pointer's place below") { static_cast<void>(match.input.focus().pointer.acquire(5)); }
    match.move(3, 4);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == 100 * PIXEL);
}

TEST_CASE("a frame passes over removed objects and teams numbered outside the six") {
    InputMatch match;
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    sim::Team stray{};
    stray.block.team = 7;
    static_cast<void>(match.state.objects.add(match.state.objects.root(), stray));
    sim::Team zero{};
    static_cast<void>(match.state.objects.add(match.state.objects.root(), zero));
    match.state.objects.remove(match.worm_id());
    match.move(3, 4);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == 103 * PIXEL);
    match.state.objects.remove(match.team_id());
    match.move(3, 4);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == 103 * PIXEL);
}

TEST_CASE("the panel's font height is the front end's") {
    InputMatch match;
    match.input.set_panel_line_height(15);
    match.input.settle(match.state, match.devices);
    match.input.panel().rebuild(match.state, 0, false);
    CHECK(match.input.panel().height() == 15 + 6);
}

TEST_CASE("the cursor's keys between steps while the engine steps frames, and a girder's cursor, are not ported") {
    InputMatch match;
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    SECTION("frame by frame") {
        // The pointer still moves the cursor after the keys.
        match.move(3, 4);
        match.input.frame(match.state, match.devices, {.step_state = 0});
        CHECK(match.input.unported().size() == 1);
        CHECK(match.input.cursor().x == 103 * PIXEL);
        CHECK(match.input.cursor().y == 54 * PIXEL);
    }

    SECTION("frame by frame with the keyboard's place below") {
        static_cast<void>(match.input.focus().keyboard.acquire(5));
        match.input.frame(match.state, match.devices, {.step_state = 0});
        CHECK(match.input.unported().empty());
    }

    SECTION("frame by frame with the keyboard's place given up") {
        match.input.focus().keyboard.release(match.input.team(1).keyboard);
        match.input.frame(match.state, match.devices, {.step_state = 0});
        CHECK(match.input.unported().empty());
    }

    SECTION("a girder") {
        match.team(1).block.weapon = sim::Weapon::GIRDER;
        match.input.frame(match.state, match.devices, {});
        CHECK(match.input.unported().size() == 1);
    }

    SECTION("a bridge kit") {
        match.team(1).block.weapon = sim::Weapon::BRIDGEKIT;
        match.input.frame(match.state, match.devices, {});
        CHECK(match.input.unported().size() == 1);
    }
}

TEST_CASE("the cursor between steps stays on the map: four pixels past its sides and two above the water") {
    InputMatch match;
    match.state.setup.map_right = wh::math::Fixed::from_int(1000);
    match.state.data.frame.water_level = 900;
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    match.move(-500, 2000);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == -4 * PIXEL);
    CHECK(match.input.cursor().y == 898 * PIXEL);
    match.move(5000, -5000);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == 1004 * PIXEL - 1);
    CHECK(match.input.cursor().y == -256 * PIXEL);
    match.state.setup.has_border = true;
    match.move(0, -1);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().y == 0);
    // Held at the ends of 32 bits.
    match.state.setup.map_left = wh::math::Fixed::from_raw(std::numeric_limits<std::int32_t>::min() + 4 * PIXEL);
    match.state.setup.map_right = wh::math::Fixed::from_raw(std::numeric_limits<std::int32_t>::max() - 4 * PIXEL);
    match.input.cursor().x = std::numeric_limits<std::int32_t>::max() - 5;
    match.move(1, 0);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == std::numeric_limits<std::int32_t>::max() - 1);
    match.input.cursor().x = std::numeric_limits<std::int32_t>::min() + 5;
    match.move(-1, 0);
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.cursor().x == std::numeric_limits<std::int32_t>::min());
}

TEST_CASE("the water's line two pixels up wraps as WA.exe's subtract and shift") {
    InputMatch match;
    match.state.data.frame.water_level = std::numeric_limits<std::int32_t>::min();
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    match.move(0, 1);
    match.input.frame(match.state, match.devices, {});
    // 0x80000000 - 2 is 0x7FFFFFFE, and that << 16 is -2 pixels.
    CHECK(match.input.cursor().y == -2 * PIXEL);
}

namespace {

// A key's press and release, a produce while it is down.
std::vector<sim::Command> stroke(InputMatch& match, Key which) {
    match.key(which, true);
    match.input.frame(match.state, match.devices, {});
    std::vector<sim::Command> commands = match.produce();
    match.key(which, false);
    match.input.frame(match.state, match.devices, {});
    return commands;
}

// The defaults, with the keys a front end may give its own panel: the arrows,
// Enter and Escape.
BindingSet panel_keys() {
    BindingSet bindings = default_bindings();
    bindings.add(Action::PANEL_LEFT, {.control = Key::LEFT});
    bindings.add(Action::PANEL_RIGHT, {.control = Key::RIGHT});
    bindings.add(Action::PANEL_UP, {.control = Key::UP});
    bindings.add(Action::PANEL_DOWN, {.control = Key::DOWN});
    bindings.add(Action::PANEL_PICK, {.control = Key::RETURN});
    bindings.add(Action::PANEL_CLOSE, {.control = Key::ESCAPE});
    return bindings;
}

// The turn's team choosing, with those keys and the front end's own panel,
// open.
InputMatch own_panel_open() {
    InputMatch match = choosing();
    match.input.set_bindings(panel_keys());
    match.input.set_own_panel(true);
    static_cast<void>(click(match, MouseButton::RIGHT));
    return match;
}

}  // namespace

TEST_CASE("a front end's own panel: the arrows move its lit cell, and Enter picks it") {
    InputMatch match = own_panel_open();
    REQUIRE(match.input.own_panel());
    REQUIRE(match.input.panel().open());
    match.input.panel().point_at({.column = 0, .row = 0});
    // The arrows are the panel's: the worm does not walk and the panel stays.
    CHECK(stroke(match, Key::DOWN).empty());
    CHECK(match.input.panel().open());
    CHECK(match.input.panel().hovered_cell() == PanelCell{.column = 0, .row = 1});
    CHECK(stroke(match, Key::RIGHT).empty());
    CHECK(match.input.panel().hovered_cell() == PanelCell{.column = 0, .row = 1});
    CHECK(stroke(match, Key::UP).empty());
    CHECK(match.input.panel().hovered_weapon() == sim::Weapon::BAZOOKA);
    CHECK(stroke(match, Key::LEFT).empty());
    CHECK(stroke(match, Key::DOWN).empty());
    CHECK(match.input.panel().hovered_weapon() == sim::Weapon::GRENADE);
    static_cast<void>(match.input.take_cues());
    const std::vector<sim::Command> commands = stroke(match, Key::RETURN);
    REQUIRE(commands.size() == 1);
    CHECK(commands[0].id == sim::MessageId::SELECT_WEAPON);
    CHECK(words(commands[0]) == std::vector<std::int32_t>{1, 1, GRENADE, 1});
    CHECK(match.input.take_cues() == std::vector{PanelCue::TAKEN});
}

TEST_CASE("a front end's own panel still picks with the pointer's first button") {
    InputMatch match = own_panel_open();
    match.input.panel().point_at({.column = 0, .row = 1});
    const std::vector<sim::Command> commands = click(match, MouseButton::LEFT);
    REQUIRE(commands.size() == 1);
    CHECK(words(commands[0]) == std::vector<std::int32_t>{1, 1, GRENADE, 1});
}

TEST_CASE("a front end's own panel takes the picks it asks for, and Escape closes it, not opening the pause menu") {
    InputMatch match = own_panel_open();
    match.input.panel().point_at({.column = 0, .row = 0});
    match.input.panel().ask_pick();
    const std::vector<sim::Command> commands = match.produce();
    REQUIRE(commands.size() == 1);
    CHECK(words(commands[0]) == std::vector<std::int32_t>{1, 1, BAZOOKA, 1});
    match.key(Key::ESCAPE, true);
    CHECK_FALSE(match.input.menu_key(match.devices));
    static_cast<void>(match.produce());
    CHECK_FALSE(match.input.panel().open());
    match.key(Key::ESCAPE, false);
    // Shut, the arrows walk again, and Escape is the menu's.
    match.input.frame(match.state, match.devices, {});
    CHECK(match.input.reader().held(match.devices, Action::WALK_LEFT) == false);
    match.key(Key::LEFT, true);
    CHECK(match.input.reader().held(match.devices, Action::WALK_LEFT));
    match.key(Key::LEFT, false);
    match.key(Key::ESCAPE, true);
    CHECK(match.input.menu_key(match.devices));
}

TEST_CASE("a front end's own panel shuts when it asks, and asks left over are dropped as it opens") {
    InputMatch match = own_panel_open();
    match.input.panel().ask_close();
    CHECK(match.produce().empty());
    CHECK_FALSE(match.input.panel().open());

    // Asked while shut: the panel opens and stays, and picks nothing.
    match.input.panel().ask_close();
    match.input.panel().ask_pick();
    static_cast<void>(click(match, MouseButton::RIGHT));
    REQUIRE(match.input.panel().open());
    CHECK(match.produce().empty());
    CHECK(match.input.panel().open());
}

TEST_CASE("a front end's own panel shut by the match gives the arrows back, and WA.exe's panel has no keys") {
    InputMatch match = own_panel_open();
    match.input.on_event(sim::WeaponChosen{.team = 1, .weapon = sim::Weapon::GRENADE, .announce = 1});
    static_cast<void>(match.produce());
    REQUIRE_FALSE(match.input.panel().open());
    match.key(Key::LEFT, true);
    CHECK(match.input.reader().held(match.devices, Action::WALK_LEFT));
    match.key(Key::LEFT, false);

    // Its own panel given up while open: the arrows close it as WA.exe's.
    static_cast<void>(click(match, MouseButton::RIGHT));
    REQUIRE(match.input.panel().open());
    match.input.set_own_panel(false);
    match.input.set_own_panel(false);
    CHECK_FALSE(match.input.own_panel());
    match.key(Key::LEFT, true);
    static_cast<void>(match.produce());
    CHECK_FALSE(match.input.panel().open());
    match.key(Key::LEFT, false);
    // Taken again while shut, its keys are not live.
    match.input.set_own_panel(true);
    CHECK_FALSE(match.input.reader().contexts().contains(Context::PANEL));
}
