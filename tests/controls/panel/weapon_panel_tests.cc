// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/panel/weapon_panel.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;
namespace sim = wh::sim;

namespace {

constexpr std::int32_t PIXEL = 0x10000;
constexpr std::int32_t LINE_HEIGHT = 10;
constexpr auto BAZOOKA = sim::Weapon::BAZOOKA;
constexpr auto HOMING = sim::Weapon::HOMING_MISSILE;
constexpr auto GRENADE = sim::Weapon::GRENADE;
constexpr auto TELEPORT = sim::Weapon::TELEPORT;
constexpr auto SELECT_WORM = sim::Weapon::SELECT_WORM;

// Team 1's alliance (0) stocked with `kind`, in function-key group `group`.
void stock(InputMatch& match, sim::Weapon kind, std::int32_t group, std::int32_t alliance = 0) {
    match.state.setup.weapons[static_cast<std::size_t>(kind)].hotkey_group = group;
    match.state.data.teams.inventories[static_cast<std::size_t>(alliance)].counts[static_cast<std::size_t>(kind)] = 1;
}

// A panel of player 0's, its team 1, the grid built from the stock.
WeaponPanel built(InputMatch& match) {
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    panel.set_team(match.state, 1);
    panel.rebuild(match.state, 0, false);
    return panel;
}

}  // namespace

TEST_CASE("allies see only the weapons and counts in their own share") {
    InputMatch match(2);
    match.state.settings.roster[1].alliance = 0;
    match.state.data.teams.teams[2].previous_alliance_group = 0;
    stock(match, BAZOOKA, 0);
    stock(match, GRENADE, 1);
    auto& first = match.state.round_gate.shares[0].emplace();
    auto& second = match.state.round_gate.shares[1].emplace();
    first[static_cast<std::size_t>(BAZOOKA)] = 3;
    second[static_cast<std::size_t>(GRENADE)] = 2;
    WeaponPanel panel = built(match);
    REQUIRE(panel.grid().row_count == 1);
    CHECK(panel.grid().cells[0][0] == BAZOOKA);
    CHECK(panel.count(match.state, static_cast<std::size_t>(BAZOOKA)) == 3);
    panel.set_team(match.state, 2);
    panel.rebuild(match.state, 0, false);
    REQUIRE(panel.grid().row_count == 1);
    CHECK(panel.grid().cells[0][0] == GRENADE);
    CHECK(panel.count(match.state, static_cast<std::size_t>(GRENADE)) == 2);
    // Shown for no team's turn, the alliance has all its teams hold.
    panel.clear_team();
    panel.rebuild(match.state, 0, false);
    REQUIRE(panel.grid().row_count == 2);
    CHECK(panel.count(match.state, static_cast<std::size_t>(BAZOOKA)) == 4);
    CHECK(panel.count(match.state, static_cast<std::size_t>(GRENADE)) == 3);
}

TEST_CASE("an open panel turns to the other ally's share when the turn shown becomes that ally's") {
    InputMatch match(2);
    match.state.settings.roster[1].alliance = 0;
    match.state.data.teams.teams[2].previous_alliance_group = 0;
    stock(match, BAZOOKA, 0);
    stock(match, GRENADE, 1);
    match.state.round_gate.shares[0].emplace()[static_cast<std::size_t>(BAZOOKA)] = 3;
    match.state.round_gate.shares[1].emplace()[static_cast<std::size_t>(GRENADE)] = 2;
    FocusStack pointer;
    WeaponPanel panel = built(match);
    panel.open_panel(pointer);
    panel.update(match.state, 0, false, 0);
    REQUIRE_FALSE(panel.stale());

    SECTION("in an online round of simultaneous turns that end at once") {
        match.state.setup.network = true;
        match.state.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
        match.state.wormhead_rules = sim::WormheadRules{.turn_mode = sim::WormheadTurnMode::SIMULTANEOUS,
                                                        .turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE};
        panel.set_team(match.state, 1);
        CHECK_FALSE(panel.stale());
        panel.set_team(match.state, 2);
        REQUIRE(panel.stale());
        panel.update(match.state, 0, false, 0);
        REQUIRE(panel.grid().row_count == 1);
        CHECK(panel.grid().cells[0][0] == GRENADE);
    }

    SECTION("in no other match, where allies share one stock") {
        panel.set_team(match.state, 2);
        CHECK_FALSE(panel.stale());
    }
}

TEST_CASE("the panel shows the alliances its player has a team in, and every one in a recording") {
    InputMatch match(3);
    match.state.settings.roster[2].player = 0;
    match.state.settings.logic_version = 51;
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    CHECK(panel.alliance_index() == 0);
    CHECK(panel.active_count() == 2);
    CHECK(panel.active_alliance(1) == 2);
    CHECK(panel.active_alliance(7) == -1);
    CHECK(panel.active_alliance(-1) == -1);
    CHECK(panel.multiple_alliances());
    CHECK(panel.stale());
    // Before logic version 51 one row of alliances is never shown.
    match.state.settings.logic_version = 50;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    CHECK_FALSE(panel.multiple_alliances());
    // A player without a team sees none.
    panel.start(match.state, 9, false, LINE_HEIGHT);
    CHECK(panel.alliance_index() == -1);
    CHECK(panel.active_count() == 0);
    // A recording shows them all.
    panel.start(match.state, 9, true, LINE_HEIGHT);
    CHECK(panel.alliance_index() == 0);
    CHECK(panel.active_count() == 3);
    CHECK(panel.multiple_alliances());
    match.state.settings.alliance_count = 1;
    panel.start(match.state, 9, true, LINE_HEIGHT);
    CHECK_FALSE(panel.multiple_alliances());
    // Never more than the six it has room for.
    match.state.settings.alliance_count = 9;
    panel.start(match.state, 9, true, LINE_HEIGHT);
    CHECK(panel.active_count() == 6);
    CHECK(panel.active_alliance(5) == 5);
}

TEST_CASE("a roster alliance past the six is not shown") {
    InputMatch match(2);
    match.state.settings.roster[1].player = 0;
    match.state.settings.roster[1].alliance = 9;
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    CHECK(panel.active_count() == 1);
}

TEST_CASE("the grid has a row for each group the alliance has a weapon in, five a row, in kind order") {
    InputMatch match;
    stock(match, HOMING, 1);
    stock(match, BAZOOKA, 1);
    stock(match, GRENADE, 3);

    for (std::int32_t kind = 20; kind < 27; ++kind) {
        stock(match, sim::weapon_kind(kind), 5);
    }

    const WeaponPanel panel = built(match);
    const WeaponGrid& grid = panel.grid();
    CHECK(grid.column_count == 5);
    CHECK(grid.row_count == 3);
    CHECK(grid.row_groups[0] == 1);
    CHECK(grid.cells[0][0] == BAZOOKA);
    CHECK(grid.cells[0][1] == HOMING);
    CHECK(grid.cells[1][0] == GRENADE);
    CHECK(grid.row_groups[2] == 5);
    CHECK(grid.cells[2][4] == sim::Weapon::SUPER_SHEEP);
    CHECK(panel.width() == 177);
    CHECK(panel.height() == LINE_HEIGHT + 3 * 29 + 6);
}

TEST_CASE("a weapon held back by its delay is shown only before logic version 406") {
    InputMatch match;
    stock(match, BAZOOKA, 1);
    match.state.data.teams.inventories[0].flags[static_cast<std::size_t>(BAZOOKA)] = -2;
    CHECK(built(match).grid().row_count == 0);
    match.state.settings.logic_version = 405;
    CHECK(built(match).grid().row_count == 1);
    match.state.settings.logic_version = InputMatch::VERSION;
    match.state.data.teams.inventories[0].flags[static_cast<std::size_t>(BAZOOKA)] = -1;
    CHECK(built(match).grid().row_count == 1);
}

TEST_CASE("the grid is empty for an alliance its player has no team in, but not for a spectator of a recording") {
    InputMatch match(2);
    stock(match, BAZOOKA, 1, 1);
    WeaponPanel panel;
    panel.start(match.state, 12, true, LINE_HEIGHT);
    panel.choose_alliance(1);
    panel.rebuild(match.state, 0, true);
    CHECK(panel.grid().row_count == 0);
    panel.rebuild(match.state, 12, true);
    CHECK(panel.grid().row_count == 1);
}

TEST_CASE("an alliance shown past the match's alliances leaves thirteen empty rows") {
    InputMatch match(2);
    stock(match, BAZOOKA, 1);
    WeaponPanel panel;
    panel.start(match.state, 0, true, LINE_HEIGHT);
    match.state.settings.alliance_count = 1;
    panel.rebuild(match.state, 0, true);
    CHECK(panel.grid().row_count == 13);
    CHECK(panel.grid().row_groups[12] == 12);
    CHECK(panel.grid().cells[0][0] == sim::Weapon::NONE);
}

TEST_CASE("cells by the panel's pixels, held to the grid, and the alliances' row below it") {
    InputMatch match(2);
    match.state.settings.roster[1].player = 0;
    stock(match, BAZOOKA, 1);
    stock(match, GRENADE, 2);
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    panel.rebuild(match.state, 0, false);
    CHECK(panel.cell_at(33 + 29 + 5, 3 + 29 + 5) == PanelCell{.column = 1, .row = 1});
    CHECK(panel.cell_at(-100, -100) == PanelCell{.column = 0, .row = 0});
    CHECK(panel.cell_at(1000, 40) == PanelCell{.column = 4, .row = 1});
    // The alliances' row, its columns 0..5.
    const std::int32_t bottom = panel.height() - 1;
    CHECK(panel.cell_at(30, bottom) == PanelCell{.column = 1, .row = 16});
    CHECK(panel.cell_at(-200, bottom) == PanelCell{.column = 0, .row = 16});
    CHECK(panel.cell_at(1000, bottom) == PanelCell{.column = 5, .row = 16});
    CHECK(panel.cell_center({.column = 1, .row = 1}) == std::array{(33 + 29 + 18) * PIXEL, (29 + 25) * PIXEL});
    CHECK(panel.cell_center({.column = -1, .row = 9}) == std::array{(33 + 18) * PIXEL, (29 + 25) * PIXEL});
    CHECK(panel.cell_center({.column = 9, .row = -2}) == std::array{(33 + 4 * 29 + 18) * PIXEL, 25 * PIXEL});
}

TEST_CASE("the alliance under the cursor, and the weapon") {
    InputMatch match(3);
    match.state.settings.roster[1].player = 0;
    stock(match, BAZOOKA, 1);
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    CHECK(panel.alliance_under_cursor() == -2);
    CHECK(panel.hovered() == WeaponPanel::Hovered{});
    panel.rebuild(match.state, 0, false);
    panel.move_cursor(40 * PIXEL, 10 * PIXEL);
    CHECK(panel.alliance_under_cursor() == -2);
    CHECK(panel.hovered() == WeaponPanel::Hovered{.weapon = BAZOOKA, .group = 1, .column = 0});
    panel.move_cursor(5 * PIXEL, (panel.height() - 1) * PIXEL);
    CHECK(panel.alliance_under_cursor() == 0);
    CHECK(panel.hovered() == WeaponPanel::Hovered{});
    panel.move_cursor(150 * PIXEL, (panel.height() - 1) * PIXEL);
    CHECK(panel.alliance_under_cursor() == -1);
    // Without the row it is a grid row.
    match.state.settings.logic_version = 50;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    panel.rebuild(match.state, 0, false);
    panel.move_cursor(40 * PIXEL, (panel.height() - 1) * PIXEL);
    CHECK(panel.alliance_under_cursor() == -2);
}

TEST_CASE("the cursor stays on the panel, and the cell under it is kept") {
    InputMatch match;
    stock(match, BAZOOKA, 1);
    WeaponPanel panel = built(match);
    panel.move_cursor(-5, -5);
    CHECK(panel.cursor_x() == 0);
    CHECK(panel.cursor_y() == 0);
    panel.move_cursor(1000 * PIXEL, 1000 * PIXEL);
    CHECK(panel.cursor_x() == panel.width() * PIXEL);
    CHECK(panel.cursor_y() == panel.height() * PIXEL);
    CHECK(panel.hovered_cell() == PanelCell{.column = 4, .row = 0});
    // The pointer's motion waits for the next move.
    panel.push_motion(-100 * PIXEL, 0);
    panel.push_motion(0, -10 * PIXEL);
    panel.apply_motion();
    CHECK(panel.cursor_x() == (panel.width() - 100) * PIXEL);
    CHECK(panel.cursor_y() == (panel.height() - 10) * PIXEL);
    panel.apply_motion();
    CHECK(panel.cursor_x() == (panel.width() - 100) * PIXEL);
    panel.push_motion(0, -5 * PIXEL);
    panel.apply_motion();
    CHECK(panel.cursor_y() == (panel.height() - 15) * PIXEL);
    // The sum wraps as WA.exe's add does: past the 32 bits it is negative,
    // and the cursor goes to the left edge.
    panel.move_cursor(panel.width() * PIXEL, 0);
    panel.push_motion(std::numeric_limits<std::int32_t>::max(), 0);
    panel.apply_motion();
    CHECK(panel.cursor_x() == 0);
}

TEST_CASE("the picture is redrawn as WA.exe redraws it: the grid, then each cell the cursor leaves and enters") {
    InputMatch match;
    stock(match, BAZOOKA, 1);
    stock(match, HOMING, 1);
    WeaponPanel panel = built(match);
    // The grid drawn, then the cursor's cell found again over it.
    const std::vector<PanelRedraw> rebuilt = panel.take_redraws();
    REQUIRE_FALSE(rebuilt.empty());
    CHECK(rebuilt.front() == PanelRedraw{GridRedrawn{}});
    CHECK(panel.take_redraws().empty());
    const auto first = panel.cell_center({.column = 0, .row = 0});
    const auto second = panel.cell_center({.column = 1, .row = 0});
    panel.move_cursor(first[0], first[1]);
    static_cast<void>(panel.take_redraws());
    // Within the cell: nothing.
    panel.move_cursor(first[0] + PIXEL, first[1]);
    CHECK(panel.take_redraws().empty());
    panel.move_cursor(second[0], second[1]);
    CHECK(panel.take_redraws() ==
          std::vector<PanelRedraw>{CellRedrawn{.cell = {.column = 0, .row = 0}, .hovered = false},
                                   CellRedrawn{.cell = {.column = 1, .row = 0}, .hovered = true},
                                   NameLineRedrawn{.cell = {.column = 1, .row = 0}}});
    // A grid redrawn drops what came before it.
    panel.move_cursor(first[0], first[1]);
    panel.rebuild(match.state, 0, false);
    const std::vector<PanelRedraw> again = panel.take_redraws();
    REQUIRE_FALSE(again.empty());
    CHECK(again.front() == PanelRedraw{GridRedrawn{}});
    CHECK(again.back() == PanelRedraw{NameLineRedrawn{.cell = {.column = 0, .row = 0}}});
}

TEST_CASE("its team's own alliance, while it may choose") {
    InputMatch match(2);
    match.state.settings.roster[1].player = 0;
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    CHECK_FALSE(panel.matches_own_alliance(match.state));
    panel.set_may_choose(true, true);
    CHECK_FALSE(panel.matches_own_alliance(match.state));
    panel.set_team(match.state, 1);
    CHECK(panel.matches_own_alliance(match.state));
    panel.choose_alliance(1);
    CHECK_FALSE(panel.matches_own_alliance(match.state));
    // The team's alliance shown again.
    panel.set_team(match.state, 1);
    CHECK(panel.alliance_index() == 0);
    panel.clear_team();
    CHECK(panel.team() == 0);
    panel.set_team(match.state, 0);
    CHECK(panel.team() == 0);
    // A team whose alliance is not shown leaves the panel as it is.
    match.state.settings.roster[1].alliance = 5;
    panel.set_team(match.state, 2);
    CHECK(panel.alliance_index() == 0);
    panel.show_alliance(1);
    CHECK(panel.alliance_index() == 1);
}

TEST_CASE("a change in whether the team may choose refreshes the grid where there is a display") {
    InputMatch match;
    FocusStack pointer;
    WeaponPanel panel = built(match);
    panel.open_panel(pointer);
    panel.update(match.state, 0, false, 0);
    REQUIRE_FALSE(panel.stale());
    panel.set_may_choose(false, true);
    CHECK_FALSE(panel.stale());
    panel.set_may_choose(true, false);
    CHECK_FALSE(panel.stale());
    panel.set_may_choose(false, true);
    CHECK(panel.stale());
}

TEST_CASE("weapons that cannot be chosen") {
    InputMatch match;
    match.state.data.teams.teams[0].active_worm = 1;
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    CHECK_FALSE(panel.unusable(match.state, BAZOOKA));
    match.state.data.teams.inventories[0].flags[static_cast<std::size_t>(BAZOOKA)] = 1;
    CHECK(panel.unusable(match.state, BAZOOKA));
    // The kinds from 67 on.
    CHECK(panel.unusable(match.state, sim::Weapon::DAMAGEX2));
    CHECK(panel.unusable(match.state, sim::Weapon::CRATE_SHOWER));
    panel.set_team(match.state, 1);
    CHECK_FALSE(panel.unusable(match.state, GRENADE));
    // The Select Worm with one worm, and with two.
    CHECK(panel.unusable(match.state, SELECT_WORM));
    match.state.data.teams.teams[0].worm_count = 2;
    match.state.data.teams.teams[0].worms[1].health = 5;
    CHECK_FALSE(panel.unusable(match.state, SELECT_WORM));
    // A worm waiting to be placed takes only the Teleport.
    match.record().control_state = sim::WormState::AWAITING_SPAWN;
    CHECK(panel.unusable(match.state, GRENADE));
    CHECK_FALSE(panel.unusable(match.state, TELEPORT));
    match.state.data.teams.teams[0].active_worm = 0;
    CHECK(panel.unusable(match.state, GRENADE));
}

TEST_CASE("before logic version 29 a utility in use cannot be chosen again") {
    InputMatch match;
    match.state.data.teams.teams[0].active_worm = 1;
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    panel.set_team(match.state, 1);
    constexpr auto UTILITY = sim::Weapon::FREEZE;
    sim::WeaponDef& definition = match.state.setup.weapons[static_cast<std::size_t>(UTILITY)];
    definition.aim_style = sim::AimStyle::IN_PLACE;
    definition.type = std::to_underlying(sim::InPlaceType::UTILITY);
    definition.parameter = 3;
    match.state.data.teams.teams[0].flags = 1U << 3U;
    CHECK_FALSE(panel.unusable(match.state, UTILITY));
    match.state.settings.logic_version = 28;
    CHECK(panel.unusable(match.state, UTILITY));
    match.state.data.teams.teams[0].flags = 0;
    CHECK_FALSE(panel.unusable(match.state, UTILITY));
    definition.type = 0;
    match.state.data.teams.teams[0].flags = 1U << 3U;
    CHECK_FALSE(panel.unusable(match.state, UTILITY));
    definition.aim_style = sim::AimStyle::AIMED;
    CHECK_FALSE(panel.unusable(match.state, UTILITY));
}

TEST_CASE("the panel opens with the pointer's place at 4, and closes giving it up") {
    FocusStack pointer;
    WeaponPanel panel;
    panel.open_panel(pointer);
    CHECK(panel.open());
    CHECK(panel.place().held());
    CHECK(panel.slide_target() == PIXEL);
    const FocusHandle place = panel.place();
    panel.open_panel(pointer);
    CHECK(panel.place() == place);
    panel.close(pointer);
    CHECK_FALSE(panel.open());
    CHECK_FALSE(panel.place().held());
    CHECK(panel.slide_target() == 0);
}

TEST_CASE("the slide eases toward its target by the frame's step") {
    InputMatch match;
    FocusStack pointer;
    WeaponPanel panel = built(match);
    panel.open_panel(pointer);
    panel.update(match.state, 0, false, PIXEL / 4);
    CHECK(panel.slide() == PIXEL / 4);
    panel.update(match.state, 0, false, PIXEL);
    CHECK(panel.slide() == PIXEL);
    panel.close(pointer);
    panel.update(match.state, 0, false, PIXEL / 4);
    CHECK(panel.slide() == 3 * PIXEL / 4);
}

TEST_CASE("an open panel refreshes when stale and finds the weapon under the cursor, unless it cannot be chosen") {
    InputMatch match;
    match.state.data.teams.teams[0].active_worm = 1;
    stock(match, BAZOOKA, 1);
    FocusStack pointer;
    WeaponPanel panel;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    panel.set_team(match.state, 1);
    panel.update(match.state, 0, false, 0);
    CHECK(panel.stale());
    panel.open_panel(pointer);
    panel.update(match.state, 0, false, 0);
    CHECK_FALSE(panel.stale());
    // Opened over nothing, the refresh moves the cursor past the row's
    // weapons.
    CHECK(panel.hovered_weapon() == sim::Weapon::NONE);
    panel.move_cursor(40 * PIXEL, 10 * PIXEL);
    panel.update(match.state, 0, false, 0);
    CHECK(panel.hovered_weapon() == BAZOOKA);
    match.state.data.teams.inventories[0].flags[static_cast<std::size_t>(BAZOOKA)] = -1;
    panel.update(match.state, 0, false, 0);
    CHECK(panel.hovered_weapon() == sim::Weapon::NONE);
    panel.move_cursor(170 * PIXEL, 10 * PIXEL);
    panel.update(match.state, 0, false, 0);
    CHECK(panel.hovered_weapon() == sim::Weapon::NONE);
}

TEST_CASE("a refreshed grid keeps the cursor on its weapon") {
    InputMatch match;
    stock(match, BAZOOKA, 1);
    stock(match, HOMING, 1);
    stock(match, GRENADE, 3);
    WeaponPanel panel = built(match);
    // Over the homing missile, a little right and below the middle.
    const auto middle = panel.cell_center({.column = 1, .row = 0});
    panel.move_cursor(middle[0] + 2 * PIXEL, middle[1] + 3 * PIXEL);
    // The bazooka gone, the homing missile is first in its row.
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(BAZOOKA)] = 0;
    panel.rebuild(match.state, 0, false);
    CHECK(panel.hovered() == WeaponPanel::Hovered{.weapon = HOMING, .group = 1, .column = 0});
    const auto now = panel.cell_center({.column = 0, .row = 0});
    CHECK(panel.cursor_x() == now[0] + 2 * PIXEL);
    CHECK(panel.cursor_y() == now[1] + 3 * PIXEL);
}

TEST_CASE("a refreshed grid finds the cursor's weapon past the rows before its group's") {
    InputMatch match;
    stock(match, BAZOOKA, 1);
    stock(match, GRENADE, 3);
    WeaponPanel panel = built(match);
    panel.move_cursor(panel.cell_center({.column = 0, .row = 1})[0], panel.cell_center({.column = 0, .row = 1})[1]);
    stock(match, HOMING, 2);
    panel.rebuild(match.state, 0, false);
    CHECK(panel.hovered() == WeaponPanel::Hovered{.weapon = GRENADE, .group = 3, .column = 0});
    // Its group gone, and every row before it: the last row.
    match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(GRENADE)] = 0;
    panel.rebuild(match.state, 0, false);
    CHECK(panel.hovered_cell().row == 1);
}

TEST_CASE("a refreshed grid without the cursor's weapon keeps its row, past the weapons in it") {
    InputMatch match;
    stock(match, BAZOOKA, 1);
    stock(match, HOMING, 1);
    stock(match, GRENADE, 3);
    WeaponPanel panel = built(match);
    panel.move_cursor(panel.cell_center({.column = 1, .row = 0})[0], panel.cell_center({.column = 1, .row = 0})[1]);
    SECTION("the weapon gone from its row") {
        match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(HOMING)] = 0;
        panel.rebuild(match.state, 0, false);
        // Its column, empty now.
        CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = 0});
        CHECK(panel.cursor_x() == panel.cell_center({.column = 1, .row = 0})[0]);
    }

    SECTION("the row gone: the next row, at its top") {
        match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(HOMING)] = 0;
        match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(BAZOOKA)] = 0;
        panel.rebuild(match.state, 0, false);
        CHECK(panel.hovered_cell().row == 0);
        CHECK(panel.cursor_y() == panel.cell_center({.column = 0, .row = 0})[1] - 22 * PIXEL);
    }

    SECTION("every row gone") {
        match.state.data.teams.inventories[0].counts = {};
        panel.rebuild(match.state, 0, false);
        CHECK(panel.grid().row_count == 0);
    }

    SECTION("a full row: to its last column") {
        for (std::int32_t kind = 20; kind < 24; ++kind) {
            stock(match, sim::weapon_kind(kind), 1);
        }

        match.state.data.teams.inventories[0].counts[static_cast<std::size_t>(HOMING)] = 0;
        panel.rebuild(match.state, 0, false);
        CHECK(panel.hovered_cell() == PanelCell{.column = 4, .row = 0});
    }
}

TEST_CASE("a refreshed grid keeps the cursor below the rows, and on the alliances' row") {
    InputMatch match(2);
    match.state.settings.roster[1].player = 0;
    stock(match, BAZOOKA, 1);
    WeaponPanel panel = built(match);
    // Off the weapons, below the row.
    panel.move_cursor(40 * PIXEL, 33 * PIXEL);
    panel.rebuild(match.state, 0, false);
    // WA.exe's offset below the rows lands a pixel lower.
    CHECK(panel.cursor_y() == 34 * PIXEL);
    // On the alliances' row it stays the same distance from the bottom.
    panel.move_cursor(40 * PIXEL, (panel.height() - 3) * PIXEL);
    stock(match, GRENADE, 3);
    panel.rebuild(match.state, 0, false);
    CHECK(panel.cursor_y() == (panel.height() - 3) * PIXEL);
}

TEST_CASE("a front end points the cursor at a cell's middle, or an alliance's, and its weapon is found at once") {
    InputMatch match(2);
    match.state.settings.roster[1].player = 0;
    stock(match, BAZOOKA, 1);
    stock(match, HOMING, 1);
    stock(match, GRENADE, 2);
    WeaponPanel panel = built(match);
    panel.point_at({.column = 1, .row = 0});
    CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = 0});
    CHECK(panel.hovered_weapon() == HOMING);
    CHECK(panel.cursor_x() == panel.cell_center({.column = 1, .row = 0})[0]);
    panel.point_at({.column = 1, .row = WeaponPanel::ALLIANCE_ROW});
    CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = WeaponPanel::ALLIANCE_ROW});
    CHECK(panel.alliance_under_cursor() == 1);
    CHECK(panel.hovered_weapon() == sim::Weapon::NONE);
    panel.point_at({.column = 0, .row = WeaponPanel::ALLIANCE_ROW});
    CHECK(panel.alliance_under_cursor() == 0);
    // Without the alliances' row, that row is held to the grid's last.
    match.state.settings.logic_version = 50;
    panel.start(match.state, 0, false, LINE_HEIGHT);
    panel.rebuild(match.state, 0, false);
    panel.point_at({.column = 0, .row = WeaponPanel::ALLIANCE_ROW});
    CHECK(panel.hovered_cell() == PanelCell{.column = 0, .row = 1});
    CHECK(panel.hovered_weapon() == GRENADE);
}

TEST_CASE("the keys step the cursor along the filled cells, the alliances' row last, held at the ends") {
    InputMatch match(2);
    match.state.settings.roster[1].player = 0;
    stock(match, BAZOOKA, 1);
    stock(match, HOMING, 1);
    stock(match, GRENADE, 2);
    // From no cell, the first: before the grid is built, the alliances'.
    WeaponPanel unbuilt;
    unbuilt.start(match.state, 0, false, LINE_HEIGHT);
    unbuilt.step(1, 1);
    CHECK(unbuilt.hovered_cell().row == WeaponPanel::ALLIANCE_ROW);
    WeaponPanel panel = built(match);
    panel.point_at({.column = 0, .row = 0});
    panel.step(1, 0);
    CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = 0});
    // Held to the row's weapons.
    panel.step(1, 0);
    CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = 0});
    // Down to a shorter row, the column held to it.
    panel.step(0, 1);
    CHECK(panel.hovered_cell() == PanelCell{.column = 0, .row = 1});
    CHECK(panel.hovered_weapon() == GRENADE);
    // The alliances' row, two alliances.
    panel.step(1, 1);
    CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = WeaponPanel::ALLIANCE_ROW});
    panel.step(5, 3);
    CHECK(panel.hovered_cell() == PanelCell{.column = 1, .row = WeaponPanel::ALLIANCE_ROW});
    panel.step(-9, -9);
    CHECK(panel.hovered_cell() == PanelCell{.column = 0, .row = 0});
    // Nothing to step over.
    WeaponPanel empty;
    empty.step(1, 0);
    CHECK(empty.hovered_cell() == PanelCell{.column = -1, .row = -1});
}

TEST_CASE("a pick asked for is taken once") {
    WeaponPanel panel;
    CHECK_FALSE(panel.take_pick());
    panel.ask_pick();
    CHECK(panel.take_pick());
    CHECK_FALSE(panel.take_pick());
}

TEST_CASE("negative slide steps do not move the panel slide out of range") {
    InputMatch match;
    FocusStack pointer;
    WeaponPanel panel = built(match);
    panel.open_panel(pointer);
    panel.update(match.state, 0, false, std::numeric_limits<std::int32_t>::min());
    CHECK(panel.slide() == 0);
    panel.update(match.state, 0, false, -1000);
    CHECK(panel.slide() == 0);
    panel.update(match.state, 0, false, std::numeric_limits<std::int32_t>::max());
    CHECK(panel.slide() == wh::math::Fixed::ONE_RAW);
}
