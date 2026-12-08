// SPDX-License-Identifier: GPL-3.0-or-later
// What the team's handler does with the cursor: taken up over the worm for a
// weapon aimed with it, put down, and put at a place (messages AIM_POSITION and SET_TARGET);
// the match keeps where it is (MatchTransient::cursor) and tells it.
#include <teams/team_records.hh>
#include <weapons/weapon_settings.hh>

#include <wh/sim/events/camera.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

MatchCursor at(std::int32_t x, std::int32_t y) { return {.x = Fixed::from_int(x), .y = Fixed::from_int(y)}; }

constexpr std::int32_t PIXEL = 0x10000;
// The weapon the tests give their own definitions.
constexpr Weapon AIMED = Weapon::SHEEP_LAUNCHER;

void send(TestMatch& match, std::uint32_t team, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.teams[team - 1], Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

// A weapon aimed at a point (a dropped one whose shot homes), or with a
// direction (a strike whose drops move across).
WeaponDef aimed_at_point() {
    WeaponDef definition{};
    definition.aim_style = AimStyle::PLACED;
    definition.options = 2;
    change_weapon_settings<LaunchSettings>(
        definition, [](LaunchSettings& launch) { launch.shots.first_shot.flight = Flight::HOMING; });
    return definition;
}

WeaponDef aimed_with_direction() {
    WeaponDef definition{};
    definition.aim_style = AimStyle::TARGETED;
    change_strike_settings(definition, [](AirStrikeWeapon& strike) { strike.drop_speed = 1; });
    return definition;
}

// Team 1's turn with its first worm, its alliance stocked with weapon `kind`.
TestMatch turn_with(Weapon kind, const WeaponDef& definition) {
    TestMatch match({1, 1});
    Team& team = match.team(1);
    team.block.has_turn = 1;
    team.block.weapon_choice_open = 1;
    weapon_def(match.state.setup, kind) = definition;
    match.state.data.teams.inventories[static_cast<std::size_t>(alliance_of(match.state, 1))]
        .counts[weapon_index(kind)] = 1;
    return match;
}

std::vector<CursorTaken> chosen(TestMatch& match, Weapon kind) {
    match.events.events.clear();
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(kind)});
    return match.events.told<CursorTaken>();
}

std::size_t released(const TestMatch& match) { return match.events.told<CursorReleased>().size(); }

}  // namespace

TEST_CASE("a weapon aimed at a point takes the cursor up 32 pixels above the worm", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_at_point());
    // The worm stands at (130, 500).
    CHECK(chosen(match, AIMED) == std::vector{CursorTaken{.team = 1, .x = 130 * PIXEL, .y = 468 * PIXEL}});
    CHECK(match.state.transient.cursor == at(130, 468));
    // The choice told, then the cursor put down and taken up.
    REQUIRE(match.events.events.size() == 3);
    CHECK(std::holds_alternative<WeaponChosen>(match.events.events[0]));
    CHECK(std::holds_alternative<CursorReleased>(match.events.events[1]));
}

TEST_CASE("a weapon aimed with a direction takes the cursor up too; another puts it down only", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_with_direction());
    CHECK(chosen(match, AIMED).size() == 1);
    weapon_def(match.state.setup, AIMED) = WeaponDef{};
    CHECK(chosen(match, AIMED).empty());
    CHECK(released(match) == 1);
}

TEST_CASE("another machine's player's weapon takes the cursor; a computer's only as this machine's player", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_at_point());
    match.team(1).block.player = 1;
    CHECK(chosen(match, AIMED).size() == 1);
    match.team(1).block.player = -1;
    CHECK(chosen(match, AIMED).empty());
    match.state.settings.local_player = -1;
    CHECK(chosen(match, AIMED).size() == 1);
}

TEST_CASE("under logic versions 483 to 486 the retreat holds the cursor back", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_at_point());
    match.manager().turn.retreat_active = 1;

    for (const std::int32_t version : {483, 486}) {
        match.state.settings.logic_version = version;
        CHECK(chosen(match, AIMED).empty());
    }

    for (const std::int32_t version : {482, 487}) {
        match.state.settings.logic_version = version;
        CHECK(chosen(match, AIMED).size() == 1);
    }

    match.manager().turn.retreat_active = 0;
    match.state.settings.logic_version = 484;
    CHECK(chosen(match, AIMED).size() == 1);
}

TEST_CASE("a worm waiting to be placed keeps the cursor where it is, above the water", "[team]") {
    TestMatch match = turn_with(Weapon::TELEPORT, aimed_at_point());
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    // The water is at 900.
    match.state.transient.cursor = at(10, 950);
    match.state.transient.camera_focus.by_reason[3].used = 1;
    CHECK(chosen(match, Weapon::TELEPORT) ==
          std::vector{CursorTaken{.team = 1, .y = 876 * PIXEL, .awaiting_spawn = true}});
    CHECK(match.state.transient.cursor == at(10, 876));
    // The camera's boxes are cleared first, for every reason, then its
    // set box is the cursor.
    CHECK(match.events.told<CameraFocusReset>() == std::vector{CameraFocusReset{.level = 14}});
    const CameraFocus& focus = match.state.transient.camera_focus;
    CHECK(focus.by_reason[3].used == 0);
    CHECK(focus.set == FocusBox{.used = 1,
                                .left = Fixed::from_int(10),
                                .top = Fixed::from_int(876),
                                .right = Fixed::from_int(10),
                                .bottom = Fixed::from_int(876)});
    // Above the water it stays.
    match.state.transient.cursor = at(10, 100);
    CHECK(chosen(match, Weapon::TELEPORT).size() == 1);
    CHECK(match.state.transient.cursor == at(10, 100));
}

TEST_CASE("the cursor over a team without its worm is noted", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_at_point());
    // Logic versions 26 to 28 do not look for the worm before.
    match.state.settings.logic_version = 27;
    match.team(1).block.worm = 2;
    match.state.data.teams.teams[0].worm_count = 2;
    CHECK(chosen(match, AIMED).empty());
    CHECK(noted(match.state, "the cursor over a team without its worm (WA.exe reads a worm that is not there)"));
}

TEST_CASE("a replay tells nothing of the cursor at a weapon's choice", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_at_point());
    match.state.transient.sync.replaying = 1;
    CHECK(chosen(match, AIMED).empty());
    CHECK(released(match) == 0);
}

TEST_CASE("message AIM_POSITION puts the cursor where its team aims", "[team]") {
    TestMatch match({1, 1});
    send(match, 2, MessageId::AIM_POSITION, {1, 40, -3});
    CHECK(match.events.events.empty());
    send(match, 1, MessageId::AIM_POSITION, {1, 40, -3});
    CHECK(match.events.told<CursorPlaced>() ==
          std::vector{
              CursorPlaced{.team = 1, .x = 40 * PIXEL, .y = -3 * PIXEL, .place_when_ready = false, .from_aim = true}});
    CHECK(match.state.transient.cursor == at(40, -3));
}

TEST_CASE("the frame after message AIM_POSITION has the camera look at the cursor, wherever it is by then", "[team]") {
    TestMatch match({1, 1});
    send(match, 1, MessageId::AIM_POSITION, {1, 40, 60});
    // Taken up over the worm in the same step.
    match.state.transient.cursor = at(70, 20);
    send(match, 1, MessageId::FRAME);
    const FocusBox& box = match.state.transient.camera_focus.by_reason[0];
    CHECK(box == FocusBox{.used = 1,
                          .left = Fixed::from_int(70),
                          .top = Fixed::from_int(20),
                          .right = Fixed::from_int(70),
                          .bottom = Fixed::from_int(20)});
    // Once only.
    CHECK(match.team(1).transient.aim_shown == 0);
}

TEST_CASE("message SET_CURSOR_WAY turns the cursor's arrow its way, the same way again too", "[team]") {
    TestMatch match({1, 1});
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, -1});
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, -1});
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, 5});
    CHECK(match.events.told<CursorTurned>() ==
          std::vector{CursorTurned{.team = 1, .way = -1}, CursorTurned{.team = 1, .way = -1}});
}

TEST_CASE("the turn's start and end, the last shot, the weapon put away and the timeout put the cursor down",
          "[team]") {
    TestMatch match({1, 1});
    match.team(1).block.has_turn = 1;
    send(match, 1, MessageId::WEAPON_USED, {1, 1, 1, 2});
    CHECK(released(match) == 0);
    send(match, 1, MessageId::WEAPON_USED, {1, 1, 2, 2});
    CHECK(released(match) == 1);
    send(match, 1, MessageId::WEAPON_PUT_AWAY, {1});
    CHECK(released(match) == 2);
    send(match, 2, MessageId::TIMEOUT);
    CHECK(match.events.told<CursorReleased>().back() == CursorReleased{.team = 2});
    send(match, 1, MessageId::TURN_ENDS, {1});
    CHECK(released(match) == 4);
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(released(match) == 5);
}

TEST_CASE("another of the team's worms taking the turn puts the cursor down", "[team]") {
    TestMatch match({2, 1});
    send(match, 1, MessageId::SWITCH_WORM, {1, 2});
    CHECK(match.events.told<CursorReleased>() == std::vector{CursorReleased{.team = 1}});
    // Another team's is not this team's.
    send(match, 1, MessageId::SWITCH_WORM, {2, 1});
    CHECK(released(match) == 1);
}

TEST_CASE("the Teleport's target puts the cursor where the worm fits, and down", "[team]") {
    TestMatch match = turn_with(Weapon::TELEPORT, WeaponDef{});
    match.team(1).block.weapon = Weapon::TELEPORT;
    match.worm(1, 1).block.has_turn = 1;
    send(match, 1, MessageId::SET_TARGET, {1, 1, (200 << 16) | 300, 1, 1});
    CHECK(match.events.told<CursorPlaced>() ==
          std::vector{CursorPlaced{.team = 1, .x = 300 * PIXEL, .y = 200 * PIXEL}});
    CHECK(match.state.transient.cursor == at(300, 200));
    CHECK(released(match) == 1);
}

TEST_CASE("a Teleport target without a direction waits for the worm; one where it does not fit keeps the cursor up",
          "[team]") {
    TestMatch match = turn_with(Weapon::TELEPORT, WeaponDef{});
    match.team(1).block.weapon = Weapon::TELEPORT;
    match.worm(1, 1).block.has_turn = 1;
    match.state.settings.logic_version = 469;
    // Below the lowest place, 1000.
    send(match, 1, MessageId::SET_TARGET, {1, 1, (1000 << 16) | 310, 0, 1});
    CHECK(match.events.told<CursorPlaced>() ==
          std::vector{CursorPlaced{.team = 1, .x = 310 * PIXEL, .y = 1000 * PIXEL, .place_when_ready = true}});
    CHECK(released(match) == 0);
    // Before logic version 469 it goes down anyway.
    match.state.settings.logic_version = 468;
    send(match, 1, MessageId::SET_TARGET, {1, 1, (1000 << 16) | 310, 1, 1});
    CHECK(released(match) == 1);
}

TEST_CASE("a target keeps the cursor up while the worm keeps a weapon aimed with it", "[team]") {
    TestMatch match = turn_with(AIMED, WeaponDef{});
    match.team(1).block.weapon = Weapon::NONE;
    match.worm(1, 1).block.has_turn = 1;
    const auto target = [&](WormState state) {
        match.record(1, 1).control_state = state;
        match.events.events.clear();
        send(match, 1, MessageId::SET_TARGET, {1, 1, (200 << 16) | 300, 1, 1});
        return released(match) == 0;
    };
    CHECK_FALSE(target(WormState::AIMING));
    match.team(1).transient.weapon_traits.uses_cursor = 1;
    CHECK(target(WormState::AIMING));
    CHECK(target(WormState::AWAITING_SPAWN));
    CHECK(target(WormState::JET_PACK));
    CHECK(target(WormState::NINJA_ROPE));
    CHECK(target(WormState::PARACHUTE));
    CHECK_FALSE(target(WormState::FALLING));
    CHECK_FALSE(target(WormState::WALKING));
    CHECK_FALSE(target(WormState::KNOCKED));
    match.state.settings.super_weapons = SuperWeapons::ON;
    match.state.settings.logic_version = 384;
    CHECK_FALSE(target(WormState::KNOCKED));
    match.state.settings.logic_version = 385;
    CHECK(target(WormState::KNOCKED));
}

TEST_CASE("a weapon taken by its team is told, with whether a player chose it", "[team]") {
    TestMatch match = turn_with(AIMED, aimed_at_point());
    match.events.events.clear();
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(AIMED), 1});
    CHECK(match.events.told<WeaponChosen>() == std::vector{WeaponChosen{.team = 1, .weapon = AIMED, .announce = 1}});
    // The aim message (WEAPON_SCAN) is not a choice.
    match.events.events.clear();
    send(match, 1, MessageId::WEAPON_SCAN, {1, 1, std::to_underlying(AIMED), 1});
    CHECK(match.events.told<WeaponChosen>().empty());
}
