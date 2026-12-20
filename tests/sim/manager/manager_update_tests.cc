// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own work at the end of each frame (manager_update.cc,
// the manager's frame): the clocks, the timer box, the utilities, the time's
// end and the retreat, the turn's and the round's end, and what comes
// before the next turn.
#include <manager/manager_update.hh>
#include <manager/standings.hh>
#include <match/camera.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/camera.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/state/zone.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

// The match generator's state after `count` draws on `frame`.
std::uint32_t after_draws(std::uint32_t state, std::uint32_t frame, int count) {
    wh::math::MatchRandom random(state);

    for (int draw = 0; draw < count; ++draw) {
        random.next(frame);
    }

    return random.state();
}

// The manager's update, as the end of its frame runs it.
void update(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            update_turn(object, delivery);
        }
    });
}

// Team 1's turn, with 30 seconds left, in a match of teams that are each
// their own alliance, so the round goes on while they stand. The physics
// still runs, so the update stops once the turn's own work is done.
TestMatch turn_match(std::initializer_list<int> worms = {1, 1}) {
    TestMatch match(worms);
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.data.frame.physics_countdown = 5;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.team = 1;
    turn.worm = 1;
    turn.last_team = 1;
    turn.last_worm = 1;
    turn.turn_time_left_ms = 30000;
    match.team(1).block.has_turn = 1;
    match.worm(1, 1).block.has_turn = 1;
    return match;
}

// Team 1's time runs out this frame.
TestMatch out_of_time() {
    TestMatch match = turn_match();
    match.manager().turn.turn_time_left_ms = 20;
    return match;
}

// Team 1's turn with the physics settled and another worm hurt, its damage
// still to show.
TestMatch hurt_turn() {
    TestMatch match = turn_match();
    match.state.data.frame.physics_countdown = 0;
    match.manager().frame.team_count = 2;
    match.record(2, 1).pending_damage = 10;
    return match;
}

// Between turns of a match of teams that are each their own alliance: the
// last turn's end is under way, the physics has settled and the scheduler's
// next team is team 1. A fixed wind of strength 0 keeps the next turn's
// start from drawing more than its worm's greeting.
TestMatch between_turns(std::initializer_list<int> worms = {1, 1}) {
    TestMatch match(worms);
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.fixed_wind = true;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_end_phase = 1;
    turn.scheduler_team_count = static_cast<std::uint32_t>(worms.size());

    for (std::uint32_t team = 1; team <= worms.size(); ++team) {
        turn.cursors.teams[team - 1] = team;
    }

    return match;
}

// Team 1's alliance's weapons.
AllianceInventory& inventory(TestMatch& match) { return match.state.data.teams.inventories[0]; }

// A crate kind waits in the crate bag (bag pair 3).
void fill_crate_bag(TestMatch& match, std::uint32_t kind) {
    ShuffleBag& bag = match.state.data.random.bags[6];
    bag.remaining = 1;
    bag.entries[0] = kind;
}

// Somewhere for crates to fall: a 64 pixel square map, ground from row 50
// and the water at row 60, logic version 500, the launcher the crates go
// under and entity handles 9 and 10 free.
void give_map(TestMatch& match) {
    MatchState& state = match.state;
    state.settings.logic_version = 500;
    state.setup.map_width = 64;
    state.setup.map_height = 64;
    state.data.frame.water_level = 60;
    CollisionMask& mask = state.landscape.mask;
    mask.width = 64;
    mask.height = 64;
    mask.stride = 8;
    mask.rows.assign(std::size_t{8} * 64, 0);
    std::fill(mask.rows.begin() + std::ptrdiff_t{400}, mask.rows.end(), std::uint8_t{0xFF});
    EventListener launcher{};
    launcher.keys = {.first = 0, .second = 25};
    state.objects.add(match.root, launcher);
    state.data.handles.free_slots[0] = 9;
    state.data.handles.free_slots[1] = 10;
    state.data.handles.free_slot_count = 2;
}

}  // namespace

TEST_CASE("a running turn's clock counts its time down and the match's up", "[manager update]") {
    TestMatch match = turn_match();
    update(match);
    CHECK(match.manager().turn.turn_time_left_ms == 29980);
    CHECK(match.state.data.frame.turn_time_ms == 20u);
    CHECK(match.state.data.frame.match_time_ms == 20u);
}

TEST_CASE("the turn's clock stops while its worm is done, a retreat runs or the timer is frozen", "[manager update]") {
    for (const auto stop : {&ManagerTurnBlock::worm_turn_ended, &ManagerTurnBlock::retreat_active,
                            &ManagerTurnBlock::retreat_time_ms, &ManagerTurnBlock::timer_frozen}) {
        TestMatch match = turn_match();
        ManagerTurnBlock& turn = match.manager().turn;
        turn.*stop = 1;
        // The worm still moves: no retreat starts.
        match.record(1, 1).turn_running = 1;
        update(match);
        CHECK(turn.turn_time_left_ms == 30000);
        CHECK(match.state.data.frame.turn_time_ms == 0u);
        CHECK(match.state.data.frame.match_time_ms == 20u);
    }
}

TEST_CASE("with the scheme's wait the turn's clock stops while its worm's turn runs", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.timer_waits_for_worm = true;
    const ManagerTurnBlock& turn = match.manager().turn;
    update(match);
    CHECK(turn.turn_time_left_ms == 29980);
    match.record(1, 1).turn_running = 1;
    update(match);
    CHECK(turn.turn_time_left_ms == 29980);
    CHECK(match.state.data.frame.turn_time_ms == 20u);
}

TEST_CASE("the turn's time runs out at zero, and its clock goes on", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_time_left_ms = 30;
    // The worm's move holds the time's end off.
    match.record(1, 1).turn_running = 1;
    update(match);
    CHECK(turn.turn_time_left_ms == 10);
    update(match);
    CHECK(turn.turn_time_left_ms == 0);
    update(match);
    CHECK(turn.turn_time_left_ms == 0);
    CHECK(match.state.data.frame.turn_time_ms == 60u);
    CHECK(turn.team == 1u);
}

TEST_CASE("the round's time runs down with the turn's, but not while the worms are placed", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.round_time_left_ms = 1000;
    update(match);
    CHECK(turn.round_time_left_ms == 980u);
    turn.cursors.placing_worms = 1;
    update(match);
    CHECK(turn.round_time_left_ms == 980u);
}

TEST_CASE("when the round's time runs out a random count of turns leads to sudden death", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.round_time_left_ms = 20;
    match.state.data.frame.frame = 7;
    match.state.data.random.match_random = 12345;
    update(match);
    CHECK(turn.round_time_left_ms == 0u);
    wh::math::MatchRandom random(12345);
    const auto draw = static_cast<std::uint8_t>(random.next(7));
    // One draw; its low byte over the two teams.
    CHECK(turn.sudden_death_turns == draw % 2u + 1u);
    CHECK(match.state.data.random.match_random == random.state());
}

TEST_CASE("without the team draw the round's end leaves the sudden death count alone", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.no_team_draw_after_delay = true;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.round_time_left_ms = 10;
    update(match);
    CHECK(turn.round_time_left_ms == 0u);
    CHECK(turn.sudden_death_turns == 0u);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("sudden death drawn among no teams is noted", "[manager update]") {
    TestMatch match = turn_match();
    match.state.data.teams.team_count = 0;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.round_time_left_ms = 20;
    update(match);
    CHECK(noted(match.state, "a division WA.exe faults on (sudden death without teams)"));
    CHECK(turn.round_time_left_ms == 0u);
    CHECK(turn.sudden_death_turns == 0u);
    // The draw was made before the division.
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("the HUD's team figure rises a tenth of the way to its target, rounded up, and never falls",
          "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    TeamRecord& record = match.state.data.teams.teams[0];
    record.hud_figure = 100;
    update(match);
    CHECK(turn.animated_value_target == 100);
    CHECK(turn.animated_value == 10);
    turn.animated_value = 95;
    update(match);
    CHECK(turn.animated_value == 96);
    record.hud_figure = 50;
    update(match);
    CHECK(turn.animated_value == 96);
    CHECK(turn.animated_value_target == 50);
    // Between turns no team is shown.
    turn.last_team = 0;
    record.hud_figure = 300;
    update(match);
    CHECK(turn.animated_value_target == 50);
}

TEST_CASE("the timer box catches up a tenth of the way and drops at once", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    // A frozen timer keeps the time left where it is.
    turn.timer_frozen = 1;
    turn.turn_time_left_ms = 10000;
    update(match);
    CHECK(turn.smoothed_turn_time_ms == 1000u);
    update(match);
    CHECK(turn.smoothed_turn_time_ms == 1900u);
    turn.turn_time_left_ms = 1500;
    update(match);
    CHECK(turn.smoothed_turn_time_ms == 1500u);
}

TEST_CASE("in its last five seconds the timer box pulses faster and marks each second", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.timer_frozen = 1;
    turn.turn_time_left_ms = 5000;
    turn.smoothed_turn_time_ms = 5000;
    update(match);
    CHECK(turn.timer_urgency == 1638u);
    CHECK(turn.timer_warning_played == 0u);
    turn.turn_time_left_ms = 1000;
    turn.smoothed_turn_time_ms = 1000;
    update(match);
    // 50 - (1000 + 999) / 100 = 31, in 16.16 over 500, on top of the usual
    // step.
    CHECK(turn.timer_urgency == 1638u + 5701u);
    CHECK(turn.timer_warning_played == 1u);
    CHECK(turn.last_timer_second == 1u);
    // Between turns the box only pulses.
    turn.team = 0;
    turn.turn_time_left_ms = 3000;
    turn.smoothed_turn_time_ms = 3000;
    update(match);
    CHECK(turn.timer_urgency == 1638u + 5701u + 1638u);
    CHECK(turn.last_timer_second == 1u);
}

TEST_CASE("the timer box slides toward its target and snaps to it once close", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.timer_target = 0x10000;
    update(match);
    CHECK(turn.timer_shown == 3276u);
    turn.timer_shown = 0x10000 - 3275;
    update(match);
    CHECK(turn.timer_shown == 0x10000u);
    turn.timer_target = 0;
    update(match);
    CHECK(turn.timer_shown == 0x10000u - 3276u);
}

TEST_CASE("a turn whose time runs out ends", "[manager update]") {
    TestMatch match = out_of_time();
    update(match);
    const ManagerTurnBlock& turn = match.manager().turn;
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
    // Message TURN_ENDS ended the team's turn and its worm's.
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.worm(1, 1).block.has_turn == 0u);
}

namespace {

// Team 1's time runs out with its worm still to be placed, on a map 640 by
// 480 whose landscape the drop point's sampler does not take (so the
// fallbacks place it).
TestMatch placing(std::int32_t version, bool border) {
    TestMatch match = out_of_time();
    match.state.settings.logic_version = version;
    match.state.setup.map_width = 640;
    match.state.setup.map_height = 480;
    match.state.setup.has_border = border;
    match.state.data.frame.lowest_spawn_y = 400;
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    return match;
}

}  // namespace

TEST_CASE("a worm waiting to be placed when its time runs out is aimed at a place and fired", "[manager update]") {
    struct Case {
        std::int32_t version;
        bool border;
        std::int32_t y;
        bool ends;
    };

    for (const Case& test : {Case{500, true, 399, false}, Case{42, true, 464, true}, Case{500, false, -7, false},
                             Case{41, false, -120, false}, Case{1, true, 464, false}, Case{1, false, -120, false}}) {
        CAPTURE(test.version, test.border);
        TestMatch match = placing(test.version, test.border);
        const WormBlock& worm = match.worm(1, 1).block;
        const std::int32_t before_x = worm.target_x;
        const std::int32_t before_y = worm.target_y;
        update(match);

        if (test.version >= 2) {
            CHECK(worm.target_y == test.y * 0x10000);

            if (test.border) {
                CHECK(worm.target_x == 320 * 0x10000);
            } else {
                CHECK(worm.target_x < 640 * 0x10000);
            }
        } else {
            // Below logic version 2 the target goes with no direction, which
            // the worm turns down from logic version -1.
            CHECK(worm.target_x == before_x);
            CHECK(worm.target_y == before_y);
        }

        CHECK((match.state.data.random.game_state == GameState::FAULT) == test.ends);
        // The camera is set on it above where a worm may be placed.
        const FocusBox& set = match.state.transient.camera_focus.set;
        CHECK(set.used == (test.y < match.state.data.frame.lowest_spawn_y ? 1 : 0));

        if (set.used != 0) {
            CHECK(set.top == wh::math::Fixed::from_int(test.y));
        }

        if (test.border) {
            CHECK((set.used == 0 || set.left == wh::math::Fixed::from_int(320)));
        }
    }
}

TEST_CASE("a worm waiting to be placed is put where a 9 by 16 box fits, clear of the worms if it can be",
          "[manager update]") {
    TestMatch match = placing(500, false);
    match.state.setup.map_width = 64;
    match.state.setup.map_height = 64;
    match.state.landscape.mask = testing::empty_mask(64, 64);
    testing::fill(match.state.landscape.mask, 0, 40, 64, 64);
    match.state.data.frame.water_level = 60;
    update(match);
    const WormBlock& worm = match.worm(1, 1).block;
    // Standing on the ground: the box's bottom row is the one above it.
    CHECK(worm.target_y == (40 - 16 + 9) * 0x10000);
    CHECK(worm.target_x >= 4 * 0x10000);
    CHECK(worm.target_x <= (64 - 9 + 4) * 0x10000);
}

TEST_CASE("below logic version 2 a worm waiting to be placed is put where a crate's 24 by 29 box fits",
          "[manager update]") {
    TestMatch match = placing(1, false);
    match.state.setup.map_width = 64;
    match.state.setup.map_height = 64;
    match.state.landscape.mask = testing::empty_mask(64, 64);
    testing::fill(match.state.landscape.mask, 0, 40, 64, 64);
    match.state.data.frame.water_level = 60;
    update(match);
    // The camera looks at it: the box's bottom row on the ground.
    const FocusBox& set = match.state.transient.camera_focus.set;
    CHECK(set.top == wh::math::Fixed::from_int(40 - 29 + 19));
    CHECK(set.left >= wh::math::Fixed::from_int(12));
    CHECK(set.left <= wh::math::Fixed::from_int(64 - 24 + 12));
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a worm waiting to be placed on a map of no width is reported", "[manager update]") {
    for (const std::int32_t version : {500, 1}) {
        CAPTURE(version);
        TestMatch flat = placing(version, false);
        flat.state.setup.map_width = 0;
        update(flat);
        CHECK(noted(flat.state, "a division WA.exe faults on (a map of no width)"));
    }
}

TEST_CASE("with a retreat on timeout the worm gets its retreat when its time runs out", "[manager update]") {
    TestMatch match = out_of_time();
    Settings& settings = match.state.settings;
    settings.retreat_on_timeout = true;
    settings.retreat_seconds = 3;
    settings.min_retreat_seconds = 1;
    settings.logic_version = 487;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.timer_target = 0x10000;
    match.team(1).block.weapon = Weapon::SHEEP_LAUNCHER;
    match.worm(1, 1).block.weapon = 5;
    match.state.data.frame.worm_select = 1;
    update(match);
    CHECK(turn.team == 1u);
    CHECK(turn.retreat_active == 1u);
    CHECK(turn.retreat_time_total_ms == 3000u);
    CHECK(turn.timer_target == 0u);
    // Message TIMEOUT put the team's and the worm's weapon away and took the
    // worm's choice away.
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    CHECK(match.worm(1, 1).block.weapon == 0u);
    CHECK(match.state.data.frame.worm_select == 0u);

    // Before logic version 485 nobody is told.
    TestMatch old = out_of_time();
    old.state.settings.retreat_on_timeout = true;
    old.team(1).block.weapon = Weapon::SHEEP_LAUNCHER;
    update(old);
    CHECK(old.manager().turn.retreat_active == 1u);
    CHECK(old.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);
}

TEST_CASE("a worm that keeps control, or one flung, gets the shorter retreat when its time runs out",
          "[manager update]") {
    for (const WormState state :
         {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE, WormState::KNOCKED}) {
        TestMatch match = out_of_time();
        Settings& settings = match.state.settings;
        settings.retreat_on_timeout = true;
        settings.retreat_seconds = 3;
        settings.min_retreat_seconds = 1;
        match.record(1, 1).control_state = state;
        update(match);
        CHECK(match.manager().turn.retreat_time_total_ms == 1000u);
    }
}

TEST_CASE("from logic version 487 a dead worm's turn ends when its time runs out, retreat or not", "[manager update]") {
    for (const auto& [version, ended] : {std::pair{487, true}, std::pair{486, false}}) {
        TestMatch match = out_of_time();
        match.state.settings.retreat_on_timeout = true;
        match.state.settings.logic_version = version;
        match.record(1, 1).control_state = WormState::DEAD;
        update(match);
        const ManagerTurnBlock& turn = match.manager().turn;
        CHECK((turn.team == 0u) == ended);
        CHECK(turn.retreat_active == (ended ? 0u : 1u));
    }
}

TEST_CASE("the time's end waits while the worm is done, a retreat runs or the timer is frozen", "[manager update]") {
    for (const auto hold : {&ManagerTurnBlock::worm_turn_ended, &ManagerTurnBlock::retreat_active,
                            &ManagerTurnBlock::retreat_time_ms, &ManagerTurnBlock::timer_frozen}) {
        TestMatch match = turn_match();
        ManagerTurnBlock& turn = match.manager().turn;
        turn.turn_time_left_ms = 0;
        turn.*hold = 100;
        update(match);
        CHECK(turn.team == 1u);
        CHECK(turn.turn_end_phase == 0u);
    }
}

TEST_CASE("utilities 67 and 68 set their bits in the team's flags and are used up", "[manager update]") {
    TestMatch match = turn_match();
    MatchState& state = match.state;
    state.setup.weapons[67].parameter = 4;   // bit 0x10: the team walks fast
    state.setup.weapons[68].parameter = 32;  // the shift is taken modulo 32: bit 1, low gravity
    state.settings.gravity = 0x10000;
    inventory(match).counts[67] = 1;
    inventory(match).counts[68] = 2;
    update(match);
    CHECK(state.data.teams.teams[0].flags == 0x11u);
    CHECK(inventory(match).counts[67] == 0);
    CHECK(inventory(match).counts[68] == 0);
    CHECK(state.data.frame.movement_speed == 2u);
    CHECK(state.data.frame.gravity_percent == 50);
    // Half the scheme's gravity.
    CHECK(state.world.water.gravity == 0x8000);
}

TEST_CASE("each step that gets to the turn tells a frontend to work out the crate spy again", "[manager update]") {
    TestMatch match = turn_match();
    update(match);
    REQUIRE(match.events.told<CratesShownUpdated>().size() == 1u);
    CHECK(match.events.told<CratesShownUpdated>()[0].team == static_cast<std::int32_t>(match.manager().turn.team));
    CHECK(match.manager().turn.team != 0u);
}

TEST_CASE("stacking utilities count down, and one whose bit is already set waits", "[manager update]") {
    TestMatch match = turn_match();
    MatchState& state = match.state;
    state.settings.utilities_stack = true;
    state.setup.weapons[67].parameter = 4;
    inventory(match).counts[67] = 3;
    // A negative count is endless and is not counted down.
    inventory(match).counts[68] = -1;
    update(match);
    CHECK(state.data.teams.teams[0].flags == 0x11u);
    CHECK(inventory(match).counts[67] == 2);
    CHECK(inventory(match).counts[68] == -1);
    update(match);
    CHECK(inventory(match).counts[67] == 2);
}

TEST_CASE("a delayed utility is used only while a worm waits to be placed, under the newer weapon rules",
          "[manager update]") {
    for (const auto& [awaiting, rules, used] :
         {std::tuple{0u, 484, false}, std::tuple{1u, 483, false}, std::tuple{1u, 484, true}}) {
        TestMatch match = turn_match();
        match.state.setup.weapons[67].parameter = 4;
        match.state.data.teams.worm_awaiting_spawn = awaiting;
        match.state.setup.weapon_rules_version = rules;
        inventory(match).flags[67] = 2;  // two turns of delay left
        inventory(match).counts[67] = 1;
        update(match);
        CHECK((match.state.data.teams.teams[0].flags == 0x10u) == used);
        CHECK(inventory(match).counts[67] == (used ? 0 : 1));
    }
}

TEST_CASE("no utility is used while the worms are placed, from logic version 484", "[manager update]") {
    for (const auto& [version, used] : {std::pair{484, false}, std::pair{483, true}}) {
        TestMatch match = turn_match();
        match.state.settings.logic_version = version;
        match.state.setup.weapons[67].parameter = 4;
        match.manager().turn.cursors.placing_worms = 1;
        inventory(match).counts[67] = 1;
        update(match);
        CHECK(inventory(match).counts[67] == (used ? 0 : 1));
    }
}

TEST_CASE("delayed more time and a delayed crate shower wait", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.crate_limit = 4;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.timer_frozen = 1;
    turn.turn_time_left_ms = 10000;
    AllianceInventory& weapons = inventory(match);

    for (const std::size_t utility : {69u, 70u}) {
        weapons.flags[utility] = 1;  // a turn of delay left
        weapons.counts[utility] = 1;
    }

    update(match);
    CHECK(turn.turn_time_left_ms == 10000);
    CHECK(turn.turn_time_doublings == 0u);
    CHECK(turn.crate_shower_started == 0u);
    CHECK(turn.crate_shower_left == 0u);
    CHECK(weapons.counts[69] == 1);
    CHECK(weapons.counts[70] == 1);
}

TEST_CASE("more time adds the turn's time and its retreat's, over the count of doublings", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.turn_time_left_ms = 10000;
    // While the retreat runs the turn's clock stands still.
    turn.retreat_time_ms = 3000;
    inventory(match).counts[69] = 1;
    update(match);
    CHECK(turn.turn_time_left_ms == 20000);
    // Doubled, then a frame of the retreat.
    CHECK(turn.retreat_time_ms == 5980u);
    CHECK(turn.turn_time_doublings == 1u);
    CHECK(inventory(match).counts[69] == 0);
    inventory(match).counts[69] = 1;
    update(match);
    CHECK(turn.turn_time_left_ms == 30000);
    CHECK(turn.retreat_time_ms == 5980u + 5980u / 2u - 20u);
    CHECK(turn.turn_time_doublings == 2u);
}

TEST_CASE("more time leaves the retreat before logic version 210, and a long turn from version 43",
          "[manager update]") {
    TestMatch early = turn_match();
    early.state.settings.logic_version = 209;
    ManagerTurnBlock& early_turn = early.manager().turn;
    early_turn.turn_time_left_ms = 10000;
    early_turn.retreat_time_ms = 3000;
    inventory(early).counts[69] = 1;
    update(early);
    CHECK(early_turn.turn_time_left_ms == 20000);
    CHECK(early_turn.retreat_time_ms == 2980u);

    // A turn shown as 32768 seconds or more keeps its time from version 43.
    for (const auto& [version, time_ms] : {std::pair{43, 40000000}, std::pair{42, 80000000}}) {
        TestMatch match = turn_match();
        match.state.settings.logic_version = version;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.timer_frozen = 1;
        turn.turn_time_left_ms = 40000000;
        turn.smoothed_turn_time_ms = 40000000;
        inventory(match).counts[69] = 1;
        update(match);
        CHECK(turn.turn_time_left_ms == time_ms);
    }
}

TEST_CASE("from logic version 494 the scheme's limit caps the doublings a turn", "[manager update]") {
    // Each case: the limit, the doublings already made, the utility's count,
    // then the turn's time and the doublings after it.
    for (const auto& [limit, before, amount, time_ms, after] :
         {std::tuple{3, 1u, 5, 20000, 3u}, std::tuple{5, 0u, 2, 30000, 2u}, std::tuple{0, 0u, 2, 30000, 2u},
          std::tuple{4, 1u, -1, 25000, 4u}}) {
        TestMatch match = turn_match();
        match.state.settings.logic_version = 494;
        match.state.settings.utility_turn_limit = static_cast<std::uint8_t>(limit);
        ManagerTurnBlock& turn = match.manager().turn;
        turn.timer_frozen = 1;
        turn.turn_time_left_ms = 10000;
        turn.turn_time_doublings = before;
        inventory(match).counts[69] = amount;
        update(match);
        CHECK(turn.turn_time_left_ms == time_ms);
        CHECK(turn.turn_time_doublings == after);
        CHECK(inventory(match).counts[69] == 0);
    }
}

TEST_CASE("a negative amount of more time without a limit makes the turn and its retreat endless", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.logic_version = 494;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.retreat_time_ms = 3000;
    inventory(match).counts[69] = -1;
    update(match);
    CHECK(turn.turn_time_left_ms == 0x7FFFFFFF);
    // Then the frame's step of the retreat.
    CHECK(turn.retreat_time_ms == 0x7FFFFFFFu - 20u);
    // The count takes the amount less one: below zero.
    CHECK(turn.turn_time_doublings == 0xFFFFFFFFu);
    CHECK(inventory(match).counts[69] == 0);

    // Without a retreat running none starts.
    TestMatch idle = turn_match();
    idle.state.settings.logic_version = 494;
    inventory(idle).counts[69] = -1;
    update(idle);
    CHECK(idle.manager().turn.turn_time_left_ms == 0x7FFFFFFF);
    CHECK(idle.manager().turn.retreat_time_ms == 0u);
}

TEST_CASE("the scheme's limit stops more time once reached", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.utility_turn_limit = 2;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.timer_frozen = 1;
    turn.turn_time_left_ms = 10000;
    turn.turn_time_doublings = 2;
    inventory(match).counts[69] = 1;
    update(match);
    CHECK(turn.turn_time_left_ms == 10000);
    CHECK(turn.turn_time_doublings == 2u);
    // Used up all the same.
    CHECK(inventory(match).counts[69] == 0);
}

TEST_CASE("stacked more time counts down by what it gave", "[manager update]") {
    // The count, then what is left of it.
    for (const auto& [amount, left] : {std::pair{7, 2}, std::pair{-1, -1}}) {
        TestMatch match = turn_match();
        Settings& settings = match.state.settings;
        settings.logic_version = 494;
        settings.utilities_stack = true;
        settings.utility_turn_limit = 5;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.timer_frozen = 1;
        turn.turn_time_left_ms = 10000;
        inventory(match).counts[69] = amount;
        update(match);
        // Five doublings fit under the limit: the time grows by five times
        // itself.
        CHECK(turn.turn_time_left_ms == 60000);
        CHECK(turn.turn_time_doublings == 5u);
        CHECK(inventory(match).counts[69] == left);
    }
}

namespace {

// A 64 pixel square map, ground from row 50, the crates' launcher and a
// handle, and the crate bag holding the Bazooka: a Crate Shower's crate
// falls.
void shower_map(TestMatch& match) {
    match.state.setup.map_width = 64;
    match.state.setup.map_height = 64;
    match.state.data.frame.water_level = 60;
    CollisionMask& mask = match.state.landscape.mask;
    mask.width = 64;
    mask.height = 64;
    mask.stride = 8;
    mask.rows.assign(std::size_t{8} * 64, 0);
    std::fill(mask.rows.begin() + std::ptrdiff_t{400}, mask.rows.end(), std::uint8_t{0xFF});
    EventListener launcher{};
    launcher.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
    match.state.objects.add(match.root, launcher);
    match.state.data.handles.free_slots[0] = 9;
    match.state.data.handles.free_slot_count = 1;
    match.state.data.random.bags[4].remaining = 1;
    match.state.data.random.bags[4].entries[0] = 1;
}

}  // namespace

TEST_CASE("a crate shower starts once a turn with the scheme's crate limit", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.crate_limit = 4;
    shower_map(match);
    ManagerTurnBlock& turn = match.manager().turn;
    turn.crate_shower_timer_ms = 99;
    inventory(match).counts[70] = 1;
    update(match);
    // Its first crate falls in the same frame.
    CHECK(turn.crate_shower_left == 3u);
    CHECK(turn.crate_shower_started == 1u);
    CHECK(turn.crate_shower_timer_ms == 4000);
    CHECK(match.state.transient.crate_count == 1);
    CHECK(inventory(match).counts[70] == 0);
    turn.crate_shower_left = 2;
    inventory(match).counts[70] = 1;
    update(match);
    CHECK(turn.crate_shower_left == 2u);
    CHECK(inventory(match).counts[70] == 0);
}

TEST_CASE("a stacked crate shower counts down when it starts", "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.utilities_stack = true;
    match.state.settings.crate_limit = 4;
    inventory(match).counts[70] = 2;
    shower_map(match);
    update(match);
    CHECK(match.manager().turn.crate_shower_left == 3u);
    CHECK(inventory(match).counts[70] == 1);
    update(match);
    CHECK(inventory(match).counts[70] == 1);
}

TEST_CASE("a crate shower is left alone once the worm is done", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.crate_shower_left = 3;
    turn.crate_shower_timer_ms = 20;
    turn.worm_turn_ended = 1;
    update(match);
    CHECK(turn.crate_shower_left == 3u);
    CHECK(turn.crate_shower_timer_ms == 20);
}

TEST_CASE("before logic version 29 the turn keeps the gravity it has", "[manager update]") {
    for (const auto& [version, percent, gravity] : {std::tuple{28, 70, 0xB333}, std::tuple{29, 100, 0x10000}}) {
        TestMatch match = turn_match();
        match.state.settings.logic_version = version;
        match.state.settings.gravity = 0x10000;
        match.state.data.frame.gravity_percent = 70;
        update(match);
        CHECK(match.state.data.frame.gravity_percent == percent);
        CHECK(match.state.world.water.gravity == gravity);
    }
}

TEST_CASE("a worm out of control readies its turn for the snapshot, and the scheme may keep the turn",
          "[manager update]") {
    TestMatch match = turn_match();
    match.state.settings.hurt_keeps_turn = true;
    match.record(1, 1).control_state = WormState::FLYING;
    update(match);
    CHECK(match.state.transient.sync.ready == 1u);
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("a hurt worm's turn ends once its move is over", "[manager update]") {
    TestMatch match = turn_match();
    match.record(1, 1).pending_damage = 10;
    update(match);
    const ManagerTurnBlock& turn = match.manager().turn;
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(match.state.transient.sync.ready == 0u);

    // Once a snapshot is taken the turn's end marks it ready.
    TestMatch snapped = turn_match();
    snapped.record(1, 1).pending_damage = 10;
    snapped.state.transient.sync.snapshot_taken = 1;
    update(snapped);
    CHECK(snapped.state.transient.sync.ready == 1u);
    CHECK(snapped.manager().turn.team == 0u);

    // A turn already ready stays so.
    TestMatch ready = turn_match();
    ready.record(1, 1).pending_damage = 10;
    ready.state.transient.sync.ready = 1;
    update(ready);
    CHECK(ready.state.transient.sync.ready == 1u);
    CHECK(ready.manager().turn.team == 0u);
}

TEST_CASE("a dead worm's turn ends", "[manager update]") {
    TestMatch match = turn_match();
    match.record(1, 1).control_state = WormState::DEAD;
    update(match);
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
}

TEST_CASE("a retreat starts once the worm's move is over", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.retreat_active = 1;
    turn.retreat_time_total_ms = 3000;
    match.team(1).block.weapon_choice_open = 1;
    match.record(1, 1).turn_running = 1;
    update(match);
    CHECK(turn.retreat_active == 1u);
    CHECK(turn.retreat_time_ms == 0u);
    match.record(1, 1).turn_running = 0;
    turn.retreat_expired = 1;
    update(match);
    CHECK(turn.retreat_active == 0u);
    CHECK(turn.retreat_expired == 0u);
    CHECK(turn.retreat_time_ms == 3000u);
    CHECK(turn.team == 1u);
    // Message CLOSE_WEAPON_CHOICE closed the team's weapon choice; RETREAT_STARTS blocked its reselect and
    // held its worm's charge.
    CHECK(match.team(1).block.weapon_choice_open == 0);
    CHECK(match.team(1).block.reselect_blocked == 1);
    CHECK(match.worm(1, 1).block.charge_suspended == 1u);
}

TEST_CASE("a retreat without a length lasts a frame", "[manager update]") {
    for (const std::uint32_t total : {0u, 0x80000000u}) {
        TestMatch match = turn_match();
        ManagerTurnBlock& turn = match.manager().turn;
        turn.retreat_active = 1;
        turn.retreat_time_total_ms = total;
        update(match);
        CHECK(turn.retreat_time_ms == 1u);
    }
}

TEST_CASE("when the retreat runs out the worm is done", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.retreat_time_ms = 40;
    update(match);
    CHECK(turn.retreat_time_ms == 20u);
    CHECK(turn.worm_turn_ended == 0u);
    update(match);
    CHECK(turn.retreat_time_ms == 0u);
    CHECK(turn.retreat_expired == 1u);
    CHECK(turn.worm_turn_ended == 1u);
    // Message WORM_DONE told the team and its worm.
    CHECK(match.team(1).block.worm_done == 1);
    CHECK(match.worm(1, 1).block.turn_ending == 1u);
}

TEST_CASE("an expired retreat ends the turn once the team's weapon is done", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.retreat_expired = 1;
    turn.worm_turn_ended = 1;
    match.team(1).block.busy = 1;
    update(match);
    CHECK(turn.team == 1u);
    match.team(1).block.busy = 0;
    update(match);
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
}

TEST_CASE("an expired retreat without the team's object is noted", "[manager update]") {
    TestMatch match = turn_match();
    match.manager().turn.retreat_expired = 1;
    match.state.objects.remove(match.teams[0]);
    update(match);
    CHECK(noted(match.state, "a retreat's end without the team's object"));
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("a dropped crate stops falling once the physics has settled", "[manager update]") {
    TestMatch match = turn_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.drop_falling = 1;
    update(match);
    CHECK(turn.drop_falling == 1u);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(turn.drop_falling == 0u);
}

TEST_CASE("the scheme's setup queue is noted while a turn runs", "[manager update]") {
    for (const auto& [index, queued] : {std::pair{1, true}, std::pair{2, false}}) {
        TestMatch match = turn_match();
        match.state.settings.setup_queue_count = 2;
        match.manager().turn.setup_queue_index = index;
        update(match);
        CHECK(noted(match.state, "the scheme's setup queue") == queued);
    }
}

TEST_CASE("the round's end during a turn ends the turn", "[manager update]") {
    TestMatch match = turn_match();
    match.state.data.frame.physics_countdown = 0;
    match.state.data.random.game_state = GameState::OVER;
    update(match);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("damage to show ends the worm's move", "[manager update]") {
    TestMatch match = hurt_turn();
    update(match);
    CHECK(match.manager().turn.worm_turn_ended == 1u);
    // Message WORM_DONE told the team and its worm.
    CHECK(match.team(1).block.worm_done == 1);
    CHECK(match.worm(1, 1).block.turn_ending == 1u);
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("damage to show leaves a worm that still moves or keeps control", "[manager update]") {
    TestMatch moving = hurt_turn();
    moving.record(1, 1).turn_running = 1;
    update(moving);
    CHECK(moving.manager().turn.worm_turn_ended == 0u);

    for (const WormState state :
         {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE}) {
        TestMatch match = hurt_turn();
        match.record(1, 1).control_state = state;
        update(match);
        CHECK(match.manager().turn.worm_turn_ended == 0u);
    }

    // Before logic version 231 keeping control does not help.
    TestMatch old = hurt_turn();
    old.state.settings.logic_version = 230;
    old.record(1, 1).control_state = WormState::JET_PACK;
    update(old);
    CHECK(old.manager().turn.worm_turn_ended == 1u);
}

TEST_CASE("damage to show waits for the retreat", "[manager update]") {
    TestMatch active = hurt_turn();
    active.manager().turn.retreat_active = 1;
    // The retreat starts once the worm's move is over.
    active.record(1, 1).turn_running = 1;
    update(active);
    CHECK(active.manager().turn.worm_turn_ended == 0u);

    TestMatch counting = hurt_turn();
    counting.manager().turn.retreat_time_ms = 1000;
    update(counting);
    CHECK(counting.manager().turn.worm_turn_ended == 0u);
    CHECK(counting.manager().turn.retreat_time_ms == 980u);
}

TEST_CASE("with the worm done and its retreat still running the turn's end waits", "[manager update]") {
    TestMatch match = turn_match();
    MatchState& state = match.state;
    state.data.frame.physics_countdown = 0;
    // A snapshot that would ask for the replay.
    state.transient.sync.snapshot_taken = 1;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.worm_turn_ended = 1;
    turn.retreat_time_ms = 100;
    update(match);
    CHECK(turn.retreat_time_ms == 80u);
    CHECK(state.transient.sync.replay_requested == 0u);
    CHECK(turn.team == 1u);
}

TEST_CASE("an alliance whose must-survive worm died surrenders before the next turn", "[manager update]") {
    TestMatch match = between_turns({2, 1});
    match.state.settings.roster[0].must_survive[1] = 1;
    match.record(1, 2).health = 0;
    update(match);
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
    // The next turn waits.
    CHECK(match.manager().turn.turn_end_phase == 1u);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("an alliance whose passive team is out surrenders before the next turn", "[manager update]") {
    TestMatch match = between_turns({1, 1, 1});
    match.set_alliance(2, 0);
    match.state.settings.roster[1].passive = 1;
    match.state.data.teams.teams[1].eliminated = 1;
    update(match);
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("the turn's damage shows once the team panel has slid out", "[manager update]") {
    TestMatch match = between_turns();
    Manager& manager = match.manager();
    manager.frame.team_count = 2;
    match.record(2, 1).pending_damage = 10;
    match.state.data.teams.turn_kills = 2;
    match.state.data.teams.teams[0].previous_alliance_group = 30;
    update(match);
    CHECK(manager.frame.panel_target == 0x10000);
    CHECK(manager.turn.reacted == 0u);
    CHECK(match.state.data.teams.turn_kills == 2u);
    manager.frame.panel_shown = 0x10000;
    update(match);
    // Message SHOW_DAMAGE reached the manager; the turn's kills and damage are done.
    CHECK(manager.turn.reacted == 1u);
    CHECK(match.state.data.teams.turn_kills == 0u);
    CHECK(match.state.data.teams.teams[0].previous_alliance_group == 0);
    CHECK(manager.turn.team == 0u);
}

TEST_CASE("an out-of-order team panel swaps once it has slid out", "[manager update]") {
    TestMatch match = between_turns();
    build_standings(match.state);
    // Team 2 has more health than team 1 above it.
    match.record(1, 1).health = 50;
    Manager& manager = match.manager();
    update(match);
    CHECK(manager.frame.panel_target == 0x10000);
    CHECK(match.state.transient.standings.alliances.swap_index == -1);
    manager.frame.panel_shown = 0x10000;
    update(match);
    CHECK(match.state.transient.standings.alliances.swap_index == 0);
    CHECK(manager.turn.team == 0u);
}

TEST_CASE("a dead worm blows up once the turn's worm is done, the turn keeping its speed", "[manager update]") {
    TestMatch match = turn_match({1, 2});
    MatchState& state = match.state;
    state.data.frame.physics_countdown = 0;
    // Long after the snapshot: no replay is asked for.
    state.data.frame.frame = 5000;
    state.transient.sync.snapshot_taken = 1;
    state.data.frame.movement_speed = 2;
    state.data.random.event_this_turn = 1;
    Manager& manager = match.manager();
    manager.frame.team_count = 2;
    manager.turn.worm_turn_ended = 1;
    match.record(2, 1).health = 0;
    update(match);
    // Message COLLAPSE to the dead worm.
    CHECK(match.worm(2, 1).block.landing_kind == LandingKind::FALLEN);
    CHECK(manager.frame.panel_target == 0x10000);
    CHECK(state.data.random.event_this_turn == 0u);
    CHECK(state.transient.sync.snapshot_taken == 0u);
    CHECK(state.data.frame.movement_speed == 2u);
}

TEST_CASE("between turns a dead worm's blow-up sets the speed and the gravity back", "[manager update]") {
    TestMatch match = between_turns({1, 2});
    match.manager().frame.team_count = 2;
    match.record(2, 1).health = 0;
    match.state.data.frame.movement_speed = 2;
    match.state.data.frame.gravity_percent = 50;
    update(match);
    CHECK(match.worm(2, 1).block.landing_kind == LandingKind::FALLEN);
    CHECK(match.state.data.frame.movement_speed == 1u);
    CHECK(match.state.data.frame.gravity_percent == 100);
}

TEST_CASE("a beaten team drops off the team panel once it has slid out", "[manager update]") {
    TestMatch match = between_turns({1, 1, 1});
    build_standings(match.state);
    match.state.data.teams.teams[2].eliminated = 1;
    Manager& manager = match.manager();
    update(match);
    CHECK(manager.frame.panel_target == 0x10000);
    CHECK(match.state.transient.standings.teams[2].drop_state == DropState::NONE);
    manager.frame.panel_shown = 0x10000;
    update(match);
    CHECK(match.state.transient.standings.teams[2].drop_state == DropState::FALLING);
    // The team's reaction is queued.
    CHECK(match.state.transient.queued_team_reaction == 3);
}

TEST_CASE("between turns a queued line is said before a beaten team drops off", "[manager update]") {
    TestMatch match = between_turns({1, 1, 1});
    build_standings(match.state);
    match.state.data.teams.teams[2].eliminated = 1;
    match.manager().frame.panel_shown = 0x10000;
    match.state.transient.lines.tail = 1;
    update(match);
    CHECK(match.state.transient.standings.teams[2].drop_state == DropState::NONE);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("the round's end first marks where its announcements start", "[manager update]") {
    TestMatch match = between_turns();
    match.state.data.random.game_state = GameState::OVER;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.worm_turn_ended = 1;
    update(match);
    CHECK(turn.standing_cursor == 1u);
    CHECK(turn.turn_end_phase == 0u);
    CHECK(turn.worm_turn_ended == 0u);
    CHECK(turn.round_over == 0u);
    // Two alliances still stand: no draw is said.
    CHECK(match.state.transient.lines.head == 0u);
}

TEST_CASE("a round that ends with nobody standing is a draw", "[manager update]") {
    TestMatch match = between_turns();
    match.state.data.teams.teams[0].eliminated = 1;
    match.state.data.teams.teams[1].eliminated = 1;
    update(match);
    CHECK(match.manager().turn.standing_cursor == 1u);
    // The draw's line, picked with a draw of the generator.
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
    CHECK(match.state.data.frame.physics_countdown == 150);
}

TEST_CASE("the round's end announces each standing team, then the round is over", "[manager update]") {
    TestMatch match = between_turns();
    MatchState& state = match.state;
    state.data.random.game_state = GameState::OVER;
    Manager& manager = match.manager();
    manager.turn.standing_cursor = 1;
    update(match);
    // Message ROUND_OVER, then team 1's announcement.
    CHECK(manager.frame.crowd_called == 1u);
    CHECK(match.worm(1, 1).block.celebrating == 1u);
    CHECK(manager.turn.standing_cursor == 2u);
    CHECK(manager.turn.round_over == 0u);
    // Each announcement holds the physics and says a line; the next waits
    // for both.
    state.data.frame.physics_countdown = 0;
    state.transient.lines.tail = state.transient.lines.head;
    update(match);
    CHECK(match.worm(2, 1).block.celebrating == 1u);
    CHECK(manager.turn.standing_cursor == 3u);
    state.data.frame.physics_countdown = 0;
    state.transient.lines.tail = state.transient.lines.head;
    update(match);
    CHECK(manager.turn.round_over == 1u);
    // Over, the round's end is not played again.
    update(match);
    CHECK(manager.turn.standing_cursor == 3u);
    CHECK(manager.turn.turn_end_phase == 1u);
}

TEST_CASE("under the missions' rules the round is over without announcements", "[manager update]") {
    // Both teams have players: under rule 2 the round is over.
    TestMatch match = between_turns();
    match.state.settings.win_condition = WinCondition::PLAYERS_VS_COMPUTER;
    const Manager& manager = match.manager();
    update(match);
    CHECK(manager.turn.standing_cursor == 1u);
    CHECK(match.state.transient.lines.head == 0u);
    update(match);
    CHECK(manager.turn.round_over == 1u);
    CHECK(manager.frame.crowd_called == 1u);
    CHECK(match.worm(1, 1).block.celebrating == 0u);
}

TEST_CASE("the round's end waits for a worm's queued reaction", "[manager update]") {
    TestMatch match = between_turns();
    match.state.data.random.game_state = GameState::OVER;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.last_team = 1;
    turn.last_worm = 1;
    match.record(1, 1).queued_reactions = 2;
    update(match);
    CHECK(match.record(1, 1).queued_reactions == 0u);
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(turn.standing_cursor == 0u);
}

TEST_CASE("at a played recording's round end the teams whose players are out surrender", "[manager update]") {
    TestMatch match = between_turns();
    Settings& settings = match.state.settings;
    settings.plays_recording = true;
    settings.participant_count = 2;
    match.state.data.random.game_state = GameState::OVER;
    // Team 1's player is out of the match; team 2's is in.
    match.state.transient.presence.in_match = {0, 1};
    update(match);
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
    CHECK(match.state.data.teams.teams[1].eliminated == 0u);
    // The physics is held, and the round's end waits a frame.
    CHECK(match.state.data.frame.physics_countdown == 50);
    CHECK(match.manager().turn.standing_cursor == 0u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("at a network match's round end the teams whose players left the session surrender", "[manager update]") {
    const auto surrendered = [](auto&& change) {
        TestMatch match = between_turns();
        match.state.setup.network = true;
        match.state.data.random.game_state = GameState::OVER;
        // Team 1's player has left the session; team 2's is there. The
        // engine's flags do not count.
        match.state.local_input.peers.present = {false, true};
        match.state.transient.presence.in_match = {1, 0};
        change(match);
        update(match);
        return match.state.data.teams.teams[0].eliminated == 1u && match.state.data.teams.teams[1].eliminated == 0u;
    };
    CHECK(surrendered([](TestMatch&) {}));
    CHECK_FALSE(surrendered([](TestMatch& match) { match.state.local_input.peers.present[0] = true; }));
    CHECK_FALSE(surrendered([](TestMatch& match) { match.state.transient.presence.leave_noted[0] = 1; }));
    CHECK_FALSE(surrendered([](TestMatch& match) { match.state.setup.network = false; }));
}

TEST_CASE("a team surrenders at the round's end only when its player is out, unnoted, and the team in",
          "[manager update]") {
    const auto surrenders = [](auto&& change) {
        TestMatch match = between_turns();
        Settings& settings = match.state.settings;
        settings.plays_recording = true;
        settings.participant_count = 2;
        match.state.data.random.game_state = GameState::OVER;
        match.state.transient.presence.in_match = {0, 1};
        change(match);
        update(match);
        return match.state.data.frame.physics_countdown == 50;
    };
    CHECK(surrenders([](TestMatch&) {}));
    CHECK_FALSE(surrenders([](TestMatch& match) { match.state.settings.plays_recording = false; }));
    CHECK_FALSE(surrenders([](TestMatch& match) { match.state.settings.participant_count = 1; }));
    CHECK_FALSE(surrenders([](TestMatch& match) { match.state.transient.presence.leave_noted[0] = 1; }));
    CHECK_FALSE(surrenders([](TestMatch& match) { match.state.settings.roster[0].player = -1; }));
    CHECK_FALSE(surrenders([](TestMatch& match) { match.state.settings.roster[0].player = 13; }));
    CHECK_FALSE(surrenders([](TestMatch& match) { match.state.data.teams.teams[0].eliminated = 1; }));
}

TEST_CASE("a surrendering team named with '!' clears the board, as the reaction texts allow", "[manager update]") {
    struct Case {
        std::uint8_t plain;
        std::uint8_t set;
        std::int32_t version;
        char first;
        std::int32_t clear;
    };

    for (const Case test : {Case{0, 0, 400, '!', 1}, Case{1, 0, 400, '!', 0}, Case{0, 0, 400, 'A', 0},
                            Case{0, 6, 400, '!', 0}, Case{0, 3, 106, '!', 0}, Case{0, 3, 107, '!', 1}}) {
        CAPTURE(test.plain, test.set, test.version, test.first);
        TestMatch match = between_turns();
        Settings& settings = match.state.settings;
        settings.plays_recording = true;
        settings.participant_count = 2;
        settings.logic_version = test.version;
        match.state.setup.plain_team_names = test.plain;
        match.state.setup.message_set = test.set;
        match.state.data.teams.teams[0].name[0] = static_cast<std::uint8_t>(test.first);
        match.state.data.random.game_state = GameState::OVER;
        match.state.transient.presence.in_match = {0, 1};
        update(match);
        const auto lines = match.events.told<LineQueued>();
        REQUIRE_FALSE(lines.empty());
        CHECK(lines.back().line.clear == test.clear);
    }
}

TEST_CASE("a worm done while its turn goes on is set free again", "[manager update]") {
    for (const std::uint32_t snapshot : {0u, 1u}) {
        TestMatch match = turn_match();
        MatchState& state = match.state;
        state.data.frame.physics_countdown = 0;
        // Long after the snapshot: no replay is asked for.
        state.data.frame.frame = 5000;
        state.transient.sync.snapshot_taken = snapshot;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.worm_turn_ended = 1;
        match.team(1).block.worm_done = 1;
        match.worm(1, 1).block.turn_ending = 1;
        update(match);
        CHECK(turn.worm_turn_ended == 0u);
        CHECK(state.transient.sync.snapshot_taken == 0u);
        // Message WORM_FREE told the team and its worm.
        CHECK(match.team(1).block.worm_done == 0);
        CHECK(match.worm(1, 1).block.turn_ending == 0u);
        CHECK(turn.team == 1u);
    }
}

TEST_CASE("before any turn's end there is nothing to start", "[manager update]") {
    TestMatch match = between_turns();
    match.manager().turn.turn_end_phase = 0;
    update(match);
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 0u);
}

TEST_CASE("between turns a worm's queued reaction is said first", "[manager update]") {
    TestMatch match = between_turns();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.last_team = 1;
    turn.last_worm = 1;
    match.record(1, 1).queued_reactions = 1;
    update(match);
    CHECK(match.record(1, 1).queued_reactions == 0u);
    CHECK(match.state.transient.lines.head == 1u);
    // The next turn waits for it.
    CHECK(turn.last_team == 1u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(turn.team == 0u);
}

TEST_CASE("the turn's outcome is reacted to before the next turn, holding the physics", "[manager update]") {
    TestMatch match = between_turns();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.status_teams[0] = 1;
    update(match);
    CHECK(match.state.data.frame.physics_countdown == 100);
    CHECK(turn.status_teams[0] == 0u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(turn.team == 0u);
}

TEST_CASE("the next turn starts once the last one's end is played out", "[manager update]") {
    TestMatch match = between_turns();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.last_team = 2;
    turn.last_worm = 1;
    match.state.data.frame.movement_speed = 2;
    update(match);
    CHECK(turn.team == 1u);
    CHECK(turn.last_team == 1u);
    CHECK(turn.turn_end_phase == 0u);
    CHECK(turn.poison_pending == 1u);
    CHECK(turn.drop_pending == 1u);
    CHECK(turn.water_rise_pending == 0u);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.state.data.frame.movement_speed == 1u);
}

TEST_CASE("before logic version 92 the turn's end phase does not advance", "[manager update]") {
    for (const auto& [version, phase] : {std::pair{91, 1u}, std::pair{92, 2u}}) {
        TestMatch match = between_turns();
        match.state.settings.logic_version = version;
        match.manager().turn.poison_pending = 1;
        update(match);
        CHECK(match.manager().turn.turn_end_phase == phase);
        CHECK(match.manager().turn.poison_pending == 0u);
    }
}

TEST_CASE("a turn's end goes on from where it stopped", "[manager update]") {
    TestMatch match = between_turns();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.poison_pending = 1;
    update(match);
    CHECK(turn.turn_end_phase == 2u);
    CHECK(turn.team == 0u);
    update(match);
    CHECK(turn.turn_end_phase == 0u);
    CHECK(turn.team == 1u);
}

TEST_CASE("poisoned worms lose health at the turn's end", "[manager update]") {
    TestMatch match = between_turns();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.poison_pending = 1;
    match.worm(1, 1).block.poison = 10;
    update(match);
    // Message POISON.
    CHECK(match.record(1, 1).health == 90);
    CHECK(match.record(2, 1).health == 100);
    CHECK(turn.poison_pending == 0u);
    CHECK(turn.team == 0u);
}

TEST_CASE("from logic version 168 to 391 the poison waits for sudden death's countdown to end", "[manager update]") {
    TestMatch match = between_turns();
    match.state.settings.logic_version = 300;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.poison_pending = 1;
    turn.sudden_death_turns = 2;
    match.worm(1, 1).block.poison = 10;
    update(match);
    CHECK(match.record(1, 1).health == 100);
    CHECK(turn.sudden_death_turns == 1u);
    CHECK(turn.team == 1u);

    TestMatch late = between_turns();
    late.state.settings.logic_version = 300;
    late.manager().turn.poison_pending = 1;
    late.worm(1, 1).block.poison = 10;
    update(late);
    CHECK(late.record(1, 1).health == 90);
}

TEST_CASE("in sudden death the water rises at the turn's end", "[manager update]") {
    TestMatch match = between_turns();
    match.state.settings.water_rise_per_turn = 30;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.water_rise_pending = 1;
    update(match);
    // Message WATER_RISE: from the water's level 30 px up, over a second.
    const ManagerFrameBlock& frame = match.manager().frame;
    CHECK(frame.water_rise_from == 900 << 16);
    CHECK(frame.water_rise_to == 870 << 16);
    CHECK(frame.water_rise_seconds == 1);
    CHECK(turn.water_rise_pending == 0u);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(turn.team == 0u);
    // This scheme has no health drop.
    CHECK(match.record(1, 1).health == 100);
}

TEST_CASE("from logic version 121 a scheme without a water rise skips it", "[manager update]") {
    TestMatch match = between_turns();
    match.manager().turn.water_rise_pending = 1;
    update(match);
    CHECK(match.manager().frame.water_rise_seconds == 0);
    CHECK(match.manager().turn.water_rise_pending == 1u);
    CHECK(match.manager().turn.team == 1u);

    TestMatch old = between_turns();
    old.state.settings.logic_version = 120;
    old.manager().turn.water_rise_pending = 1;
    update(old);
    CHECK(old.manager().frame.water_rise_seconds == 1);
    CHECK(old.manager().frame.water_rise_to == 900 << 16);
    CHECK(old.manager().turn.water_rise_pending == 0u);
}

TEST_CASE("the water's rise brings the scheme's health drop, unless sudden death ends the round", "[manager update]") {
    for (const auto& [ends_round, health] : {std::pair{false, 70}, std::pair{true, 100}}) {
        TestMatch match = between_turns();
        Settings& settings = match.state.settings;
        settings.water_rise_per_turn = 10;
        settings.sudden_death_health_drop = 30;
        settings.sudden_death_ends_round = ends_round;
        match.manager().turn.water_rise_pending = 1;
        TeamRegion& teams = match.state.data.teams;
        teams.turn_kills = 3;
        teams.teams[0].previous_alliance_group = 50;
        update(match);
        // Message HEALTH_DROP.
        CHECK(match.record(1, 1).health == health);
        CHECK(match.record(2, 1).health == health);
        CHECK(teams.turn_kills == (ends_round ? 3u : 0u));
        CHECK(teams.teams[0].previous_alliance_group == (ends_round ? 50 : 0));
    }
}

TEST_CASE("sudden death begins when its countdown of turns runs out", "[manager update]") {
    TestMatch match = between_turns();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.sudden_death_turns = 1;
    turn.round_time_left_ms = 5000;
    update(match);
    CHECK(turn.sudden_death_turns == 0u);
    CHECK(turn.sudden_death == 1u);
    CHECK(turn.water_rise_pending == 1u);
    CHECK(turn.poison_pending == 1u);
    CHECK(turn.round_time_left_ms == 0u);
    CHECK(match.state.transient.sudden_death_begun == 1u);
    CHECK(match.state.data.frame.physics_countdown == 50);
    // Its line, picked with a draw.
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
    CHECK(turn.team == 0u);
    // The scheme has no health drop.
    CHECK(match.record(1, 1).health == 100);
}

TEST_CASE("a negative health drop takes every worm down to 1 when sudden death begins", "[manager update]") {
    TestMatch match = between_turns();
    match.state.settings.sudden_death_health_drop = -1;
    match.manager().turn.sudden_death_turns = 1;
    TeamRegion& teams = match.state.data.teams;
    teams.turn_kills = 2;
    teams.teams[0].previous_alliance_group = 40;
    update(match);
    // Message HEALTH_DROP.
    CHECK(match.record(1, 1).health == 1);
    CHECK(match.record(2, 1).health == 1);
    CHECK(teams.turn_kills == 0u);
    CHECK(teams.teams[0].previous_alliance_group == 0);
}

TEST_CASE("sudden death's nuclear test raises the water for eight seconds, flashes and poisons every worm",
          "[manager update]") {
    for (const std::int32_t version : {168, 167}) {
        CAPTURE(version);
        TestMatch match = between_turns();
        Settings& settings = match.state.settings;
        settings.logic_version = version;
        settings.sudden_death_ends_round = true;
        settings.sudden_death_health_drop = 5;
        settings.water_rise_per_turn = 20;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.sudden_death_turns = 1;
        update(match);
        CHECK(match.manager().frame.water_rise_seconds == 8);
        // The camera holds no longer and is set on the water's middle.
        CHECK(match.events.told<CameraHold>() == std::vector{CameraHold{.frames = 0}});
        CHECK(match.state.transient.camera_focus.set.used == 1);
        CHECK(match.state.transient.camera_focus.set.left == half_of_pixels(match.state.setup.map_width));
        REQUIRE_FALSE(match.events.told<Flash>().empty());
        CHECK(match.events.told<Flash>()[0].seconds == 8);
        CHECK(match.worm(1, 1).block.poisoned_by == (version >= 168 ? 4U : 2U));
        CHECK(turn.water_rise_pending == 0u);
        CHECK(turn.poison_pending == 1u);
        CHECK(turn.sudden_death == 1u);
    }

    // Without a health drop nobody is poisoned.
    TestMatch clean = between_turns();
    clean.state.settings.sudden_death_ends_round = true;
    clean.state.settings.sudden_death_health_drop = -1;
    clean.manager().turn.sudden_death_turns = 1;
    update(clean);
    CHECK(clean.worm(1, 1).block.poisoned_by == 0U);
    CHECK(clean.record(1, 1).health == 100);
}

TEST_CASE("a zone that raises water keeps sudden death from raising its own water before the zone's first turn",
          "[manager update]") {
    TestMatch match = between_turns();
    enable_zone(match.state, ZoneRule{.water_turn = 4, .water_pixels = 30});
    match.state.settings.water_rise_per_turn = 10;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.sudden_death = 1;
    turn.water_rise_pending = 1;
    update(match);
    CHECK(match.events.told<WaterRise>().empty());
    CHECK(match.manager().frame.water_rise_seconds == 0);
    CHECK(turn.water_rise_pending == 0u);
    CHECK(turn.team == 0u);
    CHECK(zone_of(match.state).value().turns_to_water == 3U);

    // The next turn starts with sudden death still before the zone's first
    // water turn, and its pending rise is set for that turn's end.
    update(match);
    CHECK(match.events.told<WaterRise>().empty());
    CHECK(turn.team == 1u);
    CHECK(turn.water_rise_pending == 1u);
}

TEST_CASE("a zone's first water turn raises only the zone's water, not sudden death's", "[manager update]") {
    TestMatch match = between_turns();
    enable_zone(match.state, ZoneRule{.water_turn = 1, .water_pixels = 30});
    match.state.settings.water_rise_per_turn = 10;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.sudden_death = 1;
    turn.water_rise_pending = 1;
    update(match);
    CHECK(match.events.told<WaterRise>().empty());
    CHECK(match.manager().frame.water_rise_seconds == 0);
    CHECK(turn.water_rise_pending == 0u);
    CHECK(match.state.zone.value().water_due);

    // The zone's first water turn then raises its 30 pixels alone.
    update(match);
    CHECK(match.events.told<WaterRise>() == std::vector<WaterRise>{WaterRise{.pixels = 30, .seconds = 1}});
    CHECK(match.manager().frame.water_rise_from == 900 << 16);
    CHECK(match.manager().frame.water_rise_to == 870 << 16);
    CHECK(match.manager().frame.water_rise_seconds == 1);
    CHECK_FALSE(match.state.zone.value().water_due);
    CHECK(match.state.data.frame.physics_countdown == 12);
}

TEST_CASE("a zone's water leaves sudden death's health drop alone", "[manager update]") {
    TestMatch match = between_turns();
    enable_zone(match.state, ZoneRule{.water_turn = 4, .water_pixels = 30});
    Settings& settings = match.state.settings;
    settings.water_rise_per_turn = 10;
    settings.sudden_death_health_drop = 30;
    match.manager().turn.water_rise_pending = 1;
    TeamRegion& teams = match.state.data.teams;
    teams.turn_kills = 3;
    teams.teams[0].previous_alliance_group = 50;
    update(match);
    CHECK(match.events.told<WaterRise>().empty());
    CHECK(match.manager().frame.water_rise_seconds == 0);
    CHECK(match.record(1, 1).health == 70);
    CHECK(match.record(2, 1).health == 70);
    CHECK(teams.turn_kills == 0u);
    CHECK(teams.teams[0].previous_alliance_group == 0);
    CHECK(match.manager().turn.water_rise_pending == 0u);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("with a zone's water, sudden death begins without its own rise", "[manager update]") {
    TestMatch match = between_turns();
    enable_zone(match.state, ZoneRule{.water_turn = 4, .water_pixels = 30});
    match.state.settings.water_rise_per_turn = 10;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.sudden_death_turns = 1;
    turn.round_time_left_ms = 5000;
    update(match);
    CHECK(turn.sudden_death_turns == 0u);
    CHECK(turn.sudden_death == 1u);
    CHECK(turn.water_rise_pending == 1u);
    CHECK(turn.poison_pending == 1u);
    CHECK(turn.round_time_left_ms == 0u);
    CHECK(match.state.transient.sudden_death_begun == 1u);
    CHECK(match.state.data.frame.physics_countdown == 50);
    CHECK(match.events.told<WaterRise>().empty());
    CHECK(match.manager().frame.water_rise_seconds == 0);
}

TEST_CASE("with a zone's water, sudden death's nuclear test raises no water but still flashes, poisons and sounds",
          "[manager update]") {
    TestMatch match = between_turns();
    enable_zone(match.state, ZoneRule{.water_turn = 4, .water_pixels = 30});
    Settings& settings = match.state.settings;
    settings.sudden_death_ends_round = true;
    settings.sudden_death_health_drop = 5;
    settings.water_rise_per_turn = 20;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.sudden_death_turns = 1;
    turn.poison_pending = 0;
    update(match);
    CHECK(match.events.told<WaterRise>().empty());
    CHECK(match.manager().frame.water_rise_seconds == 0);
    CHECK(match.events.told<CameraHold>() == std::vector{CameraHold{.frames = 0}});
    CHECK(match.state.transient.camera_focus.set.used == 1);
    CHECK(match.state.transient.camera_focus.set.left == half_of_pixels(match.state.setup.map_width));
    REQUIRE_FALSE(match.events.told<Flash>().empty());
    CHECK(match.events.told<Flash>()[0].seconds == 8);
    CHECK(match.worm(1, 1).block.poisoned_by == 4U);

    const auto queued = match.events.told<SoundQueued>();
    const auto nuclear = std::ranges::find_if(queued, [](const SoundQueued& sound) {
        return sound.sound == wh::ids::Sound{wh::ids::EffectSample::INDIAN_ANTHEM};
    });
    REQUIRE(nuclear != queued.end());
    CHECK(nuclear->priority == 8);
    CHECK(nuclear->source.from == Heard::SCREEN);
    CHECK(turn.sudden_death == 1u);
    CHECK(turn.poison_pending == 1u);
    CHECK(turn.round_time_left_ms == 0u);
    CHECK(match.state.transient.sudden_death_begun == 1u);
    CHECK(match.state.data.frame.physics_countdown == 50);
}

TEST_CASE("a zone that raises no water leaves sudden death's rise alone", "[manager update]") {
    for (const ZoneRule& rule :
         {ZoneRule{.water_turn = 0, .water_pixels = 30}, ZoneRule{.water_turn = 1, .water_pixels = 0}}) {
        CAPTURE(rule.water_turn, rule.water_pixels);
        TestMatch match = between_turns();
        enable_zone(match.state, rule);
        match.state.settings.water_rise_per_turn = 30;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.water_rise_pending = 1;
        update(match);
        CHECK(match.events.told<WaterRise>() == std::vector<WaterRise>{WaterRise{.pixels = 30, .seconds = 1}});
        CHECK(match.manager().frame.water_rise_to == 870 << 16);
        CHECK(match.manager().frame.water_rise_seconds == 1);
        CHECK(turn.water_rise_pending == 0u);
        CHECK(match.state.data.frame.physics_countdown == 12);

        TestMatch nuclear = between_turns();
        enable_zone(nuclear.state, rule);
        nuclear.state.settings.sudden_death_ends_round = true;
        nuclear.state.settings.water_rise_per_turn = 20;
        nuclear.manager().turn.sudden_death_turns = 1;
        update(nuclear);
        CHECK(nuclear.events.told<WaterRise>() == std::vector<WaterRise>{WaterRise{.pixels = 20, .seconds = 8}});
        CHECK(nuclear.manager().frame.water_rise_seconds == 8);
    }
}

TEST_CASE("logic versions -1 to 1 clear the scheme's worm select when sudden death takes it away", "[manager update]") {
    // The logic version, the scheme's worm select, whether sudden death ends
    // it, and whether it is cleared.
    for (const auto& [version, select, until_sudden_death, made] :
         {std::tuple{1, WormSelect::CHOSEN, true, true}, std::tuple{-1, WormSelect::CHOSEN, true, true},
          std::tuple{2, WormSelect::CHOSEN, true, false}, std::tuple{-2, WormSelect::CHOSEN, true, false},
          std::tuple{1, WormSelect::CHOSEN, false, false}, std::tuple{1, WormSelect::RANDOM, true, true},
          std::tuple{1, WormSelect::IN_ORDER, true, false}}) {
        CAPTURE(version, select, until_sudden_death);
        TestMatch match = between_turns();
        Settings& settings = match.state.settings;
        settings.logic_version = version;
        settings.worm_select = select;
        settings.worm_select_until_sudden_death = until_sudden_death;
        match.manager().turn.sudden_death_turns = 1;
        update(match);
        CHECK(match.manager().turn.sudden_death == 1u);
        CHECK(match.state.settings.worm_select == (made ? WormSelect::IN_ORDER : select));
    }
}

TEST_CASE("while a worm waits to be placed no sudden death, crate, queue or announcement comes before its turn",
          "[manager update]") {
    TestMatch match = between_turns();
    MatchState& state = match.state;
    state.settings.crate_limit = 5;
    state.settings.event_queue_count = 1;
    state.settings.setup_queue_count = 1;
    fill_crate_bag(match, 7);
    ManagerTurnBlock& turn = match.manager().turn;
    turn.sudden_death_turns = 1;
    turn.drop_pending = 1;
    turn.match_start_pending = 1;
    turn.setup_queue_call_pending = 1;
    match.record(2, 1).control_state = WormState::AWAITING_SPAWN;
    update(match);
    CHECK(turn.sudden_death_turns == 1u);
    CHECK(turn.match_start_pending == 1u);
    CHECK(turn.setup_queue_call_pending == 1u);
    CHECK(state.transient.crate_count == 0);
    CHECK_FALSE(noted(state, "the scheme's event queue"));
    CHECK_FALSE(noted(state, "the scheme's setup queue"));
    // The waiting worm's team plays next, to place it.
    CHECK(turn.team == 2u);
    CHECK(turn.turn_time_left_ms == 10000);
}

TEST_CASE("a crate may fall for the next team after a turn", "[manager update]") {
    TestMatch match = between_turns();
    give_map(match);
    match.state.settings.crate_limit = 5;
    match.state.data.frame.gravity_percent = 50;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.drop_pending = 1;
    fill_crate_bag(match, 7);
    update(match);
    CHECK(match.state.transient.crate_count == 1);
    // The drawn kind went back into the emptied bag.
    CHECK(match.state.data.random.bags[6].remaining == 1);
    CHECK(match.state.data.random.bags[7].remaining == 0);
    // The drop's draw, the drop point's and the line's; the falling crate
    // holds the next turn back and brings the gravity back to normal.
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 3));
    CHECK(turn.team == 0u);
    CHECK(turn.drop_pending == 0u);
    CHECK(turn.drop_falling == 1u);
    CHECK(turn.drop_announced == 1u);
    CHECK(turn.drops == 1);
    CHECK(match.state.data.frame.gravity_percent == 100);
}

TEST_CASE("no crate falls from an empty kind, an empty bag or a full map", "[manager update]") {
    // The crate kind in the bag (none for an empty bag), the crates on the
    // map, and the draws made with the next turn's greeting.
    for (const auto& [kind, crates, draws] : {std::tuple{0, 0, 2}, std::tuple{-1, 0, 2}, std::tuple{7, 5, 1}}) {
        TestMatch match = between_turns();
        give_map(match);
        match.state.settings.crate_limit = 5;
        match.state.transient.crate_count = crates;
        match.manager().turn.drop_pending = 1;

        if (kind >= 0) {
            fill_crate_bag(match, static_cast<std::uint32_t>(kind));
        }

        update(match);
        CHECK(match.state.transient.crate_count == crates);
        CHECK(match.state.data.random.match_random == after_draws(0, 0, draws));
        CHECK(match.manager().turn.team == 1u);
    }
}

TEST_CASE("after a shot the scheme may drop several crates, or leave them to its periodic drops", "[manager update]") {
    // Whether the scheme drops periodically, and the draws made: three drops,
    // which hold the next turn back, or only the next turn's greeting.
    for (const auto& [periodic, draws] : {std::pair{false, 6}, std::pair{true, 1}}) {
        TestMatch match = between_turns();
        give_map(match);
        Settings& settings = match.state.settings;
        settings.crate_limit = 5;
        settings.drops_after_shot = 3;
        settings.periodic_weapon_drops = periodic;
        match.manager().turn.drop_pending = 1;
        fill_crate_bag(match, 7);
        update(match);
        CAPTURE(periodic);
        // Each drop draws twice; the first of several says its line only
        // when SettingsBlock::emulation_bucket is 4.
        CHECK(match.state.transient.crate_count == (periodic ? 0 : 3));
        CHECK(match.state.data.random.match_random == after_draws(0, 0, draws));
        CHECK(match.manager().turn.team == (periodic ? 1u : 0u));
    }
}

TEST_CASE("one crate falling of several drops after a shot holds the next turn back", "[manager update]") {
    TestMatch match = between_turns();
    give_map(match);
    Settings& settings = match.state.settings;
    settings.crate_limit = 5;
    settings.drops_after_shot = 2;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.drop_pending = 1;
    // The first draw takes kind 7 from the bag's first slot; the second
    // finds kind 0 there, and drops nothing.
    ShuffleBag& bag = match.state.data.random.bags[6];
    bag.remaining = 2;
    bag.entries[0] = 7;
    bag.entries[1] = 0;
    update(match);
    CHECK(match.state.transient.crate_count == 1);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 3));
    CHECK(turn.team == 0u);
    CHECK(turn.drop_pending == 0u);
    CHECK(turn.drop_falling == 1u);
}

TEST_CASE("drops after a shot that find the map full leave the next turn to start", "[manager update]") {
    TestMatch match = between_turns();
    give_map(match);
    Settings& settings = match.state.settings;
    settings.crate_limit = 5;
    settings.drops_after_shot = 2;
    match.state.transient.crate_count = 5;
    match.manager().turn.drop_pending = 1;
    fill_crate_bag(match, 7);
    update(match);
    CHECK(match.state.transient.crate_count == 5);
    // Neither drop draws; only the next turn's greeting does.
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("the scheme's event and setup queues are noted between turns", "[manager update]") {
    TestMatch match = between_turns();
    match.state.settings.event_queue_count = 2;
    match.state.settings.setup_queue_count = 2;
    match.manager().turn.setup_queue_call_pending = 1;
    update(match);
    CHECK(noted(match.state, "the scheme's event queue"));
    CHECK(noted(match.state, "the scheme's setup queue"));
    CHECK(match.manager().turn.setup_queue_call_pending == 0u);
    CHECK(match.manager().turn.team == 1u);

    // Queues worked through, or no call pending, note nothing.
    for (const auto& [index, pending] : {std::pair{2, 1u}, std::pair{0, 0u}}) {
        TestMatch done = between_turns();
        done.state.settings.event_queue_count = 2;
        done.state.settings.setup_queue_count = 2;
        ManagerTurnBlock& turn = done.manager().turn;
        turn.event_queue_index = 2;
        turn.setup_queue_index = index;
        turn.setup_queue_call_pending = pending;
        update(done);
        CHECK_FALSE(noted(done.state, "the scheme's event queue"));
        CHECK_FALSE(noted(done.state, "the scheme's setup queue"));
    }
}

TEST_CASE("the match's first turn is announced, under the missions' rule 3 with a line", "[manager update]") {
    // The win condition, and the lines on the board: the announcement's, if
    // any, which the first worm's greeting then clears for itself.
    for (const auto& [win_condition, lines] :
         {std::pair{WinCondition::PLAYERS_SURVIVE, 1u}, std::pair{WinCondition::LAST_ALLIANCE, 1u}}) {
        TestMatch match = between_turns();
        match.state.settings.win_condition = win_condition;
        match.manager().turn.match_start_pending = 1;
        update(match);
        CHECK(match.manager().turn.match_start_pending == 0u);
        CHECK(match.state.data.frame.physics_countdown == 50);
        CHECK(match.state.transient.lines.head == lines);
        CHECK(match.manager().turn.team == 1u);
    }
}

TEST_CASE("once sudden death has begun every turn's end raises the water", "[manager update]") {
    TestMatch match = between_turns();
    match.manager().turn.sudden_death = 1;
    update(match);
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.water_rise_pending == 1u);
}

TEST_CASE("sudden death's nuclear test plays its step sound on the screen", "[manager update]") {
    for (const bool ends_round : {true, false}) {
        CAPTURE(ends_round);
        TestMatch match = between_turns();
        match.state.settings.sudden_death_ends_round = ends_round;
        match.manager().turn.sudden_death_turns = 1;
        update(match);
        const auto queued = match.events.told<SoundQueued>();
        const auto nuclear = std::ranges::find_if(queued, [](const SoundQueued& sound) {
            return sound.sound == wh::ids::Sound{wh::ids::EffectSample::INDIAN_ANTHEM};
        });
        CHECK((nuclear != queued.end()) == ends_round);

        if (nuclear != queued.end()) {
            CHECK(nuclear->priority == 8);
            CHECK(nuclear->source.from == Heard::SCREEN);
        }
    }
}
