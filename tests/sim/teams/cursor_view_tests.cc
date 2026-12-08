// SPDX-License-Identifier: GPL-3.0-or-later
// The girder's cursor kept in view: the limits a choice of the Girder or the
// Bridge kit finds, the cursor moved to them, and the team's handler telling
// them.
#include <teams/team_records.hh>
#include <weapons/weapon_settings.hh>

#include <wh/sim/teams/cursor_view.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

constexpr std::int32_t PIXEL = 0x10000;
constexpr std::int32_t UPRIGHT = 3;  // a target handle with an upright picture

// A match 1000 x 600 pixels whose team 1 holds `weapon` with the target
// handle `upright`, its picture 20 x 70.
TestMatch girder_match(Weapon weapon = Weapon::GIRDER) {
    TestMatch match({1});
    match.state.setup.map_width = 1000;
    match.state.setup.map_height = 600;
    match.state.setup.target_images[UPRIGHT] = CollisionMask{.width = 20, .height = 70, .stride = 0, .rows = {}};
    Team& team = match.team(1);
    team.block.weapon = weapon;
    team.unhashed.target_handle = UPRIGHT;
    return match;
}

CursorKeptInView limits_of(TestMatch& match) {
    const auto limits = girder_cursor_limits(match.state, match.team(1));
    REQUIRE(limits.has_value());
    return limits.value();
}

CursorPoint at(std::int32_t x, std::int32_t y) { return {.x = x * PIXEL, .y = y * PIXEL}; }

// Limits that leave the picture the whole of a 1000 x 600 map.
CursorKeptInView whole_map() {
    return {.width = 20, .height = 70, .map_width = 1000, .map_height = 600, .right = 1000, .bottom = 600};
}

void send(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words) {
    const Payload payload = payload_of(words);
    match.deliver(match.teams[0], Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

// Team 1's turn with `weapon` in stock, aimed at a point.
TestMatch choosing(Weapon weapon) {
    TestMatch match = girder_match(Weapon::NONE);
    Team& team = match.team(1);
    team.block.has_turn = 1;
    team.block.weapon_choice_open = 1;
    WeaponDef definition{};
    definition.aim_style = AimStyle::PLACED;
    definition.options = 2;
    change_weapon_settings<LaunchSettings>(
        definition, [](LaunchSettings& launch) { launch.shots.first_shot.flight = Flight::HOMING; });
    weapon_def(match.state.setup, weapon) = definition;
    match.state.data.teams.inventories[static_cast<std::size_t>(alliance_of(match.state, 1))]
        .counts[weapon_index(weapon)] = 1;
    return match;
}

}  // namespace

TEST_CASE("only the Girder and the Bridge kit with their picture keep the cursor", "[cursor-view]") {
    TestMatch match = girder_match();
    CHECK(girder_cursor_limits(match.state, match.team(1)).has_value());
    match.team(1).block.weapon = Weapon::BRIDGEKIT;
    CHECK(girder_cursor_limits(match.state, match.team(1)).has_value());
    match.team(1).block.weapon = Weapon::BASEBALL_BAT;
    CHECK_FALSE(girder_cursor_limits(match.state, match.team(1)).has_value());
    match.team(1).block.weapon = Weapon::GIRDER;
    match.team(1).unhashed.target_handle = 4;
    CHECK_FALSE(girder_cursor_limits(match.state, match.team(1)).has_value());
    match.team(1).unhashed.target_handle = -1;
    CHECK_FALSE(girder_cursor_limits(match.state, match.team(1)).has_value());
}

TEST_CASE("the limits are the map's, 16 below the top of an old map without a border, above the water",
          "[cursor-view]") {
    TestMatch match = girder_match();
    // The water is at 900, below the map.
    CHECK(
        limits_of(match) ==
        CursorKeptInView{
            .team = 1, .width = 20, .height = 70, .map_width = 1000, .map_height = 600, .right = 1000, .bottom = 600});
    match.state.data.frame.water_level = 450;
    CHECK(limits_of(match).bottom == 450);
    match.state.settings.logic_version = 251;
    CHECK(limits_of(match).bottom == 600);
    match.state.settings.logic_version = 41;
    CHECK(limits_of(match).top == 16);
    match.state.setup.has_border = true;
    CHECK(limits_of(match).top == 0);
}

TEST_CASE("with the girder cursor kept close a bordered map keeps the picture 8 inside, and the reach holds it",
          "[cursor-view]") {
    TestMatch match = girder_match();
    match.state.settings.girder_cursor_kept_close = true;
    CHECK(limits_of(match).top == 0);
    match.state.setup.has_border = true;
    CursorKeptInView limits = limits_of(match);
    CHECK(limits.top == 8);
    CHECK(limits.left == 0);
    CHECK(limits.reach == 0);
    match.state.settings.roof_without_border = true;
    limits = limits_of(match);
    CHECK(limits.left == 8);
    CHECK(limits.right == 992);
    CHECK(limits.bottom == 592);
    // The reach, from the worm at (130, 500).
    match.state.settings.girder_reach = 50;
    limits = limits_of(match);
    CHECK(limits.reach == 50);
    CHECK(limits.worm_x == 130 * PIXEL);
    CHECK(limits.worm_y == 500 * PIXEL);
    CHECK_FALSE(limits.reach_from_corner);
    match.state.settings.logic_version = 30;
    CHECK(limits_of(match).reach_from_corner);
    // No reach without the worm.
    match.team(1).block.worm = 2;
    CHECK(limits_of(match).reach == 0);
    // Nor without SettingsBlock::girder_cursor_kept_close.
    match.team(1).block.worm = 1;
    match.state.settings.girder_cursor_kept_close = false;
    CHECK(limits_of(match).reach == 0);
}

TEST_CASE("a cursor whose picture pokes out of the limits is pushed back by as much", "[cursor-view]") {
    const CursorKeptInView limits = whole_map();
    // As in league game 262-1: 32 above a worm 45 down, the upright
    // girder's top at -22.
    CHECK(kept_in_view(limits, at(583, 13)) == at(583, 35));
    CHECK(kept_in_view(limits, at(500, 300)) == at(500, 300));
    CHECK(kept_in_view(limits, at(3, 590)) == at(10, 565));
    CHECK(kept_in_view(limits, at(995, 300)) == at(990, 300));
    // Only the whole pixels count; the fractions stay.
    CHECK(kept_in_view(limits, {.x = (5 * PIXEL) + 7, .y = 300 * PIXEL}) ==
          CursorPoint{.x = (10 * PIXEL) + 7, .y = 300 * PIXEL});
}

TEST_CASE("a picture larger than the map keeps the cursor on the map", "[cursor-view]") {
    CursorKeptInView limits = whole_map();
    limits.width = 1000;
    CHECK(kept_in_view(limits, at(-4, -4)) == at(0, 0));
    CHECK(kept_in_view(limits, at(1004, 604)) == at(1000, 600));
    CHECK(kept_in_view(limits, at(4, 4)) == at(4, 4));
    limits.width = 20;
    limits.height = 600;
    CHECK(kept_in_view(limits, at(1004, 3)) == at(1000, 3));
}

TEST_CASE("the reach pulls the cursor toward the worm, across then down", "[cursor-view]") {
    CursorKeptInView limits = whole_map();
    limits.reach = 10;
    limits.worm_x = 500 * PIXEL;
    limits.worm_y = 300 * PIXEL;
    // Within the reach it stays.
    CHECK(kept_in_view(limits, at(504, 294)) == at(504, 294));
    // 8 right and 8 down: a pixel across, then down, in turn.
    CHECK(kept_in_view(limits, at(508, 308)) == at(505, 305));
    // From the other side.
    CHECK(kept_in_view(limits, at(492, 292)) == at(495, 295));
    // Straight above: only down moves.
    CHECK(kept_in_view(limits, at(500, 280)) == at(500, 290));
    // Straight beside: across, then nothing down, then across again.
    CHECK(kept_in_view(limits, at(480, 300)) == at(490, 300));
    // Below logic version 31 from the picture's corner, 10 left and 35 up.
    limits.reach_from_corner = true;
    CHECK(kept_in_view(limits, at(510, 335)) == at(510, 335));
}

TEST_CASE("held inside after the reach, each push moves the other way toward the worm", "[cursor-view]") {
    CursorKeptInView limits = whole_map();
    limits.reach = 50;
    // A worm beyond the left pulls the cursor out; pushed back right, it
    // moves as far toward the worm's height, up or down.
    limits.worm_x = -100 * PIXEL;
    limits.worm_y = 300 * PIXEL;
    CHECK(kept_in_view(limits, at(5, 300)) == at(10, 240));
    limits.worm_y = 200 * PIXEL;
    CHECK(kept_in_view(limits, at(5, 300)) == at(10, 140));
    // Beyond the right, pushed back left.
    limits.worm_x = 1100 * PIXEL;
    limits.worm_y = 300 * PIXEL;
    CHECK(kept_in_view(limits, at(995, 200)) == at(990, 360));
    limits.worm_y = 100 * PIXEL;
    CHECK(kept_in_view(limits, at(995, 200)) == at(990, 40));
    // Above the top and below the bottom, pushed back down and up, and
    // across toward the worm's side.
    limits.worm_x = 500 * PIXEL;
    limits.worm_y = -100 * PIXEL;
    CHECK(kept_in_view(limits, at(400, 590)) == at(415, 35));
    limits.worm_y = -30 * PIXEL;
    CHECK(kept_in_view(limits, at(300, 100)) == at(515, 35));
    limits.worm_y = 700 * PIXEL;
    CHECK(kept_in_view(limits, at(400, 10)) == at(415, 565));
    limits.worm_y = 630 * PIXEL;
    CHECK(kept_in_view(limits, at(300, 500)) == at(515, 565));
}

TEST_CASE("choosing the Girder or the Bridge kit tells the cursor's limits after taking it up", "[cursor-view]") {
    for (const Weapon weapon : {Weapon::GIRDER, Weapon::BRIDGEKIT}) {
        TestMatch match = choosing(weapon);
        send(match, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(weapon)});
        REQUIRE(match.events.events.size() == 4);
        CHECK(std::holds_alternative<CursorTaken>(match.events.events[2]));
        CHECK(match.events.told<CursorKeptInView>() == std::vector{limits_of(match)});
    }

    // Another weapon tells nothing.
    TestMatch other = choosing(Weapon::SHEEP_LAUNCHER);
    send(other, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(Weapon::SHEEP_LAUNCHER)});
    CHECK(other.events.told<CursorTaken>().size() == 1);
    CHECK(other.events.told<CursorKeptInView>().empty());
    // An instant replay tells nothing of the cursor.
    TestMatch replayed = choosing(Weapon::GIRDER);
    replayed.state.transient.sync.replaying = 1;
    send(replayed, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(Weapon::GIRDER)});
    CHECK(replayed.events.told<CursorKeptInView>().empty());
}

TEST_CASE("a girder's cursor without its picture is noted", "[cursor-view]") {
    TestMatch match = choosing(Weapon::GIRDER);
    match.team(1).unhashed.target_handle = 4;
    send(match, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(Weapon::GIRDER)});
    CHECK(match.events.told<CursorKeptInView>().empty());
    CHECK(noted(match.state, "a girder's cursor without its target image"));
}
