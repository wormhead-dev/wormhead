// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn window with the SETTLE turn-end policy:
// starting every team in play, each team's own turn end and weapon messages,
// settling before the next window, and the side state kept out of WA's stream
// and checksum apart from WORMHEAD's active rules.
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/realtime.hh>
#include <worms/worm.hh>

#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/match.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <type_traits>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

TeamRecord& team_data(TestMatch& match, std::uint32_t team) { return match.state.data.teams.teams[team - 1]; }

void start(TestMatch& match, std::int32_t team) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            start_turn(object, delivery, team);
        }
    });
}

void update(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            update_turn(object, delivery);
        }
    });
}

void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

void start_realtime(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            start_realtime_turns(object, delivery);
        }
    });
}

void end_realtime(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_realtime_turns(object, delivery);
        }
    });
}

void end_team(TestMatch& match, std::uint32_t team) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_realtime_team(object, delivery, team);
        }
    });
}

TestMatch simultaneous_match(std::initializer_list<int> worms) {
    TestMatch match(worms);
    Settings& settings = match.state.settings;
    settings.logic_version = WORMHEAD_LOGIC_VERSION;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    settings.fixed_wind = true;
    settings.turn_seconds = 30;
    settings.retreat_seconds = 3;
    settings.min_retreat_seconds = 1;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::SETTLE};
    ManagerTurnBlock& turn = match.manager().turn;
    turn.scheduler_team_count = static_cast<std::uint32_t>(worms.size());
    for (std::uint32_t team = 1; team <= worms.size(); ++team) {
        turn.cursors.teams[team - 1] = team;
    }

    return match;
}

bool active(TestMatch& match, std::uint32_t team) {
    return realtime_plays(match.state, team) && match.team(team).block.has_turn != 0;
}

}  // namespace

TEST_CASE("simultaneous turns start every team in play in one window", "[realtime]") {
    TestMatch match = simultaneous_match({2, 1, 1});
    match.state.data.teams.teams[2].eliminated = 1;
    start(match, 1);

    CHECK(realtime_active(match.state));
    CHECK(realtime_turn(match.state));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.state.realtime.has_value());
    CHECK(match.state.realtime.value().playing == 0x03u);
    CHECK(realtime_plays(match.state, 1));
    CHECK(realtime_plays(match.state, 2));
    CHECK_FALSE(realtime_plays(match.state, 3));
    CHECK_FALSE(realtime_plays(match.state, 0));
    CHECK_FALSE(realtime_plays(match.state, 7));

    // The holder gets its next worm as WA does, and its turn.
    CHECK(match.team(1).block.worm == 2);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.worm(1, 2).block.has_turn == 1u);
    CHECK(team_data(match, 1).active_worm == 2u);
    CHECK(match.manager().turn.worm == 2u);

    // Every other team in play gets its next worm and its turn too.
    CHECK(match.team(2).block.worm == 1);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(match.worm(2, 1).block.has_turn == 1u);
    CHECK(team_data(match, 2).active_worm == 1u);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(team_data(match, 3).active_worm == 0u);

    // Turn starts and started notices were told for the holder and the other team.
    CHECK(match.events.told<TurnStarts>() == std::vector<TurnStarts>{TurnStarts{.team = 1}, TurnStarts{.team = 2}});
    CHECK(match.events.told<TurnStarted>() == std::vector<TurnStarted>{TurnStarted{.team = 1}, TurnStarted{.team = 2}});
}

TEST_CASE("a simultaneous window starts only when its rules are active and no worms wait to be placed", "[realtime]") {
    // WA's path has no side state and starts only the holder.
    TestMatch wa({1, 1});
    wa.state.settings.fixed_wind = true;
    start(wa, 1);
    CHECK_FALSE(realtime_active(wa.state));
    CHECK_FALSE(wa.state.realtime.has_value());
    CHECK(wa.team(1).block.has_turn == 1);
    CHECK(wa.team(2).block.has_turn == 0);

    // A WORMHEAD game with no active rule stays on WA's path.
    TestMatch plain({1, 1});
    plain.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    plain.state.settings.fixed_wind = true;
    plain.state.wormhead_rules = WormheadRules{};
    start(plain, 1);
    CHECK_FALSE(realtime_active(plain.state));
    CHECK_FALSE(plain.state.realtime.has_value());
    CHECK(plain.team(2).block.has_turn == 0);

    // A sequential rule, or simultaneous turns that do not settle, stay on WA's path.
    for (const WormheadRules& rules :
         {WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::IMMEDIATE},
          WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE}}) {
        TestMatch other({1, 1});
        other.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
        other.state.settings.fixed_wind = true;
        other.state.wormhead_rules = rules;
        start(other, 1);
        CHECK_FALSE(realtime_active(other.state));
        CHECK_FALSE(other.state.realtime.has_value());
        CHECK(other.team(2).block.has_turn == 0);
    }

    // Worms waiting to be placed keep WA's one-team placement turn.
    TestMatch placing = simultaneous_match({1, 1});
    enable_realtime(placing.state);
    placing.state.realtime.value().playing = 0x03;
    placing.manager().turn.cursors.placing_worms = 1;
    start(placing, 1);
    CHECK_FALSE(realtime_turn(placing.state));
    CHECK(placing.state.realtime.value().playing == 0);
    CHECK(placing.team(2).block.has_turn == 0);

    // No team to start, and a game already faulted, leave no window.
    TestMatch no_team = simultaneous_match({1});
    no_team.manager().turn.team = 0;
    start_realtime(no_team);
    CHECK_FALSE((no_team.state.realtime.has_value() && realtime_turn(no_team.state)));

    TestMatch faulted = simultaneous_match({1, 1});
    faulted.state.data.random.game_state = GameState::FAULT;
    start_realtime(faulted);
    CHECK_FALSE(faulted.state.realtime.has_value());

    // A fault during a start clears a kept side state's window.
    enable_realtime(faulted.state);
    faulted.state.realtime.value().playing = 0x03;
    faulted.state.realtime.value().choosing_worm = 0x02;
    faulted.state.realtime.value().ending = 1;
    faulted.manager().turn.team = 1;
    start_realtime(faulted);
    CHECK(faulted.state.realtime.value().playing == 0);
    CHECK(faulted.state.realtime.value().choosing_worm == 0);
    CHECK(faulted.state.realtime.value().ending == 0);
}

TEST_CASE("another team whose worm's object is missing stops the simultaneous window at once", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.objects.remove(match.worm_id(2, 1));
    start(match, 1);
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK(match.state.realtime.value().playing == 0x01u);
    CHECK_FALSE(realtime_plays(match.state, 2));
}

TEST_CASE("a team whose worms are out or passive does not start a simultaneous turn", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.settings.roster[1].passive = 1;
    match.state.data.teams.teams[2].worm_count = 0;
    start(match, 1);
    CHECK(match.state.realtime.value().playing == 0x01u);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
}

TEST_CASE("a team may choose its worm in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    CHECK(match.state.settings.worm_select == WormSelect::CHOSEN);
    CHECK(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));
    CHECK(match.state.realtime.value().choosing_worm == 0x02u);
    CHECK(match.state.data.frame.worm_select == 1u);

    // The holder's choice uses WA's frame flag; another team's its own bit.
    set_worm_choice(match.state, 1, false);
    CHECK_FALSE(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));
    set_worm_choice(match.state, 2, false);
    CHECK_FALSE(may_choose_worm(match.state, 2));
    set_worm_choice(match.state, 2, true);
    CHECK(may_choose_worm(match.state, 2));
    set_worm_choice(match.state, 3, true);
    CHECK_FALSE(may_choose_worm(match.state, 3));

    // Outside a simultaneous window, the frame's flag is the only choice.
    TestMatch plain({2});
    plain.state.data.frame.worm_select = 1;
    CHECK(may_choose_worm(plain.state, 1));
    set_worm_choice(plain.state, 1, false);
    CHECK_FALSE(may_choose_worm(plain.state, 1));
    set_worm_choice(plain.state, 1, true);
    CHECK(may_choose_worm(plain.state, 1));
}

TEST_CASE("a team's end turn ends only its turn in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    match.events.events.clear();

    tell(match, MessageId::END_TURN, {2});
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.worm(2, 1).block.has_turn == 0u);
    CHECK(team_data(match, 2).active_worm == 0u);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.worm(1, 1).block.has_turn == 1u);
    CHECK(team_data(match, 1).active_worm == 1u);
    CHECK(realtime_plays(match.state, 1));
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.turn_end_phase == 0u);
    CHECK(match.state.realtime.value().teams[1].shot_ended_turn == 0);
    CHECK(match.state.data.frame.physics_countdown == 100);
    CHECK(match.events.told<TurnEnds>() == std::vector<TurnEnds>{TurnEnds{.team = 2}});
    CHECK(match.events.told<RetreatEnds>() == std::vector<RetreatEnds>{RetreatEnds{.team = 2}});

    // An end turn for a team that is not playing, or outside the six, does nothing.
    match.events.events.clear();
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::END_TURN, {0});
    tell(match, MessageId::END_TURN, {7});
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.events.told<TurnEnds>().empty());

    // The last team ends the window and WA's single turn is cleared.
    tell(match, MessageId::END_TURN, {1});
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.worm(1, 1).block.has_turn == 0u);
    CHECK_FALSE(realtime_turn(match.state));
    CHECK(match.state.realtime.value().playing == 0);
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.worm == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
    CHECK(match.state.data.frame.turn_team == 0u);
    CHECK_FALSE(realtime_plays(match.state, 1));
    CHECK_FALSE(realtime_plays(match.state, 0));
    CHECK_FALSE(realtime_plays(match.state, 7));
}

TEST_CASE("the holder's end turn leaves the rest of the simultaneous window playing", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    start(match, 1);
    tell(match, MessageId::END_TURN, {1});
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(realtime_plays(match.state, 2));
    CHECK(realtime_plays(match.state, 3));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.turn_end_phase == 0u);

    // The manager's whole-turn end closes the remaining teams and the window.
    end_realtime(match);
    CHECK_FALSE(realtime_turn(match.state));
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
}

TEST_CASE("a simultaneous window's next turn waits for physics and pending actions to settle", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::END_TURN, {1});
    ManagerTurnBlock& turn = match.manager().turn;
    CHECK(turn.team == 0u);
    CHECK(turn.turn_end_phase == 1u);
    CHECK(match.state.data.frame.physics_countdown == 100);

    // Drain the two coward lines the end turns queued.
    match.state.transient.lines.head = 0;
    match.state.transient.lines.tail = 0;
    match.state.transient.lines.state = LineState::NONE;
    match.state.transient.lines.hold_ms = 0;

    // The physics holds the next turn off.
    update(match);
    CHECK(turn.team == 0u);
    match.state.data.frame.physics_countdown = 0;
    // Pending weapon effects hold it off too.
    match.team(1).block.busy = 1;
    update(match);
    CHECK(turn.team == 0u);
    match.team(1).block.busy = 0;
    match.team(2).block.walking_shots = 1;
    update(match);
    CHECK(turn.team == 0u);
    match.team(2).block.walking_shots = 0;
    match.team(2).block.detonators_out = 1;
    update(match);
    CHECK(turn.team == 0u);
    match.team(2).block.detonators_out = 0;
    match.state.transient.lose_control_timer = 1;
    update(match);
    CHECK(turn.team == 0u);
    match.state.transient.lose_control_timer = 0;

    // Settled, the next window starts with both teams again.
    update(match);
    CHECK(turn.team == 1u);
    CHECK(realtime_turn(match.state));
    CHECK(active(match, 1));
    CHECK(active(match, 2));
}

TEST_CASE("a weapon used and put away for one team leaves the holder's turn alone in a simultaneous window",
          "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 1;
    match.state.setup.weapons[1].retreat_time = 3000;
    start(match, 1);
    match.state.data.teams.teams[0].flags = 0xF;
    match.state.data.teams.teams[1].flags = 0xF;

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.realtime.value().teams[1].fired == 1);
    CHECK(match.state.realtime.value().teams[1].shot_ended_turn == 1);
    CHECK(match.state.realtime.value().teams[1].worm_turn_ended == 1);
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 3000u);
    CHECK(match.state.realtime.value().teams[0].fired == 0);
    CHECK(match.state.realtime.value().teams[0].shot_ended_turn == 0);
    CHECK(match.state.realtime.value().teams[0].worm_turn_ended == 0);
    CHECK(match.state.data.teams.teams[1].flags == 0x7u);
    CHECK(match.state.data.teams.teams[0].flags == 0xFu);
    // A repeat pending keeps the retreat time it had.
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 3000u);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    CHECK(match.team(2).block.ammo_owed == 1);
    CHECK(match.team(1).block.worm_done == 0);
    CHECK(match.team(1).block.ammo_owed == 0);
    CHECK(match.manager().turn.worm_turn_ended == 0u);
    CHECK(match.manager().turn.fired == 0u);

    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 1);
    CHECK(match.state.realtime.value().teams[0].retreat_active == 0);
    CHECK(match.manager().turn.retreat_active == 0u);
    CHECK(match.team(2).block.ammo_owed == 0);

    // The team's retreat starts once its worm's move is over.
    match.state.data.frame.physics_countdown = 0;
    match.team(2).block.weapon_choice_open = 1;
    match.record(2, 1).turn_running = 1;
    update(match);
    CHECK(match.state.realtime.value().teams[1].retreat_active == 1);
    CHECK(match.state.realtime.value().teams[1].retreat_time_ms == 0u);
    match.record(2, 1).turn_running = 0;
    update(match);
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);
    CHECK(match.state.realtime.value().teams[1].retreat_time_ms == 3000u);
    CHECK(match.state.realtime.value().teams[1].retreat_expired == 0);
    CHECK(match.team(2).block.weapon_choice_open == 0);
    CHECK(match.team(2).block.reselect_blocked == 1);
    CHECK(match.team(1).block.reselect_blocked == 0);
    CHECK(match.worm(2, 1).block.charge_suspended == 1u);
    CHECK(match.worm(1, 1).block.charge_suspended == 0u);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(match.team(1).block.has_turn == 1);

    // Its retreat counts down and its worm is done at zero.
    match.state.realtime.value().teams[1].retreat_time_ms = 40;
    update(match);
    CHECK(match.state.realtime.value().teams[1].retreat_time_ms == 20u);
    update(match);
    CHECK(match.state.realtime.value().teams[1].retreat_time_ms == 0u);
    CHECK(match.state.realtime.value().teams[1].retreat_expired == 1);
    CHECK(match.state.realtime.value().teams[1].worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 1);

    // The team's weapon still running holds the team's turn open.
    match.state.data.frame.physics_countdown = 0;
    match.team(2).block.busy = 1;
    update(match);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(realtime_plays(match.state, 2));
    match.team(2).block.busy = 0;
    update(match);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("weapon messages from a team outside the simultaneous window leave it alone", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {7, 1, 0, 1, 1, 0, 1, 1});
    CHECK(match.state.realtime.value().teams[1].fired == 0);
    CHECK(match.state.realtime.value().teams[0].fired == 0);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 1, -1});
    CHECK(noted(match.state, "message WEAPON_USED with a weapon past the table"));

    tell(match, MessageId::WEAPON_PUT_AWAY, {7, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 71});
    CHECK(noted(match.state, "message WEAPON_PUT_AWAY with a weapon past the table"));
}

TEST_CASE("a repeated placed weapon keeps its retreat in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.starts_retreat = 1;
    weapon.aim_style = AimStyle::PLACED;
    weapon.type = std::to_underlying(PlacedType::REPEATED);
    match.state.realtime.value().teams[1].retreat_time_total_ms = 7000;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 1);
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 7000u);

    // Shots keeping the turn, or worms being placed, leave the retreat due at once.
    match.state.settings.shots_keep_turn = true;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[0].retreat_active == 0);
    match.state.settings.shots_keep_turn = false;
    match.manager().turn.cursors.placing_worms = 1;
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(match.state.realtime.value().teams[0].retreat_active == 1);
}

TEST_CASE("a selected weapon during one team's retreat is refused in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    match.state.data.teams.inventories[0].counts[5] = 3;
    match.team(1).block.weapon_choice_open = 1;
    match.team(2).block.weapon_choice_open = 1;
    match.state.realtime.value().teams[1].retreat_active = 1;
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::NONE);
    tell(match, MessageId::SELECT_WEAPON, {1, 1, 5, 0});
    CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);
    tell(match, MessageId::SELECT_WEAPON, {7, 1, 5, 0});
    CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);
}

TEST_CASE("a simultaneous window's next worm choice moves only that team's worm", "[realtime]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    CHECK(match.team(1).block.worm == 2);
    CHECK(match.team(2).block.worm == 2);
    CHECK(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));

    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == 1);
    CHECK(team_data(match, 2).active_worm == 1u);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(match.team(1).block.worm == 2);
    CHECK(team_data(match, 1).active_worm == 2u);
    CHECK(match.manager().turn.worm == 2u);

    // A team outside the window, one that cannot choose, or one whose worm is
    // busy does not move.
    tell(match, MessageId::NEXT_WORM, {7});
    match.record(2, 1).turn_running = 1;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == 1);
    match.record(2, 1).turn_running = 0;
    team_data(match, 2).active_worm = 0;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == 1);

    // The holder's choice still updates WA's shown worm fields.
    tell(match, MessageId::NEXT_WORM, {1});
    CHECK(match.team(1).block.worm == 1);
    CHECK(match.manager().turn.worm == 1u);
    CHECK(match.manager().turn.last_team == 1u);
    CHECK(match.manager().turn.last_worm == 1u);

    // A team that is not playing or whose new worm's record is past the eight is skipped.
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == 1);

    TestMatch over = simultaneous_match({2, 1});
    over.state.settings.worm_select = WormSelect::CHOSEN;
    start(over, 1);
    over.team(1).block.has_turn = 0;
    team_data(over, 1).active_worm = 9;
    tell(over, MessageId::NEXT_WORM, {1});
    CHECK(over.manager().turn.worm == 9u);
}

TEST_CASE("a key on one team clears only its worm choice in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    CHECK(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));
    tell(match, MessageId::KEY_PRESSED, {2, 1});
    CHECK(may_choose_worm(match.state, 1));
    CHECK_FALSE(may_choose_worm(match.state, 2));
    tell(match, MessageId::KEY_PRESSED, {1, 1});
    CHECK_FALSE(may_choose_worm(match.state, 1));
}

TEST_CASE("a team's surrender in a simultaneous window ends only its own turn", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::SURRENDER, {2});
    CHECK(match.state.data.teams.teams[1].eliminated == 1u);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(realtime_plays(match.state, 1));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.state.data.frame.physics_countdown == 12);

    tell(match, MessageId::SURRENDER, {2});
    CHECK(match.team(1).block.has_turn == 1);
    tell(match, MessageId::SURRENDER, {7});
    CHECK(match.team(1).block.has_turn == 1);
}

TEST_CASE("the simultaneous window's time running out ends every team's turn", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    match.manager().turn.turn_time_left_ms = 0;
    match.record(2, 1).turn_running = 1;
    update(match);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.team(2).block.has_turn == 1);
    match.record(2, 1).turn_running = 0;
    update(match);
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(realtime_turn(match.state));
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
}

TEST_CASE("with a retreat on timeout every team in a simultaneous window gets its timeout", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.settings.retreat_on_timeout = true;
    start(match, 1);
    match.manager().turn.turn_time_left_ms = 0;
    match.record(2, 1).control_state = WormState::DEAD;
    team_data(match, 3).active_worm = 0;
    update(match);

    CHECK(match.state.realtime.value().ending == 1);
    CHECK(match.state.realtime.value().teams[0].retreat_active == 1);
    CHECK(match.state.realtime.value().teams[0].retreat_time_total_ms == 3000u);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK_FALSE(realtime_plays(match.state, 3));
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    CHECK(match.manager().turn.timer_target == 0u);

    // The retreat runs, ends the team's turn, and closes the window.
    update(match);
    CHECK(match.state.realtime.value().teams[0].retreat_time_ms == 3000u);
    match.state.realtime.value().teams[0].retreat_time_ms = 20;
    update(match);
    CHECK(match.state.realtime.value().teams[0].retreat_time_ms == 0u);
    CHECK(match.state.realtime.value().teams[0].retreat_expired == 1);
    update(match);
    CHECK(match.team(1).block.has_turn == 0);
    CHECK_FALSE(realtime_turn(match.state));
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("with a retreat on timeout a team keeping control gets the shorter retreat", "[realtime]") {
    TestMatch match = simultaneous_match({1});
    match.state.settings.retreat_on_timeout = true;
    start(match, 1);
    match.record(1, 1).control_state = WormState::JET_PACK;
    match.manager().turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.state.realtime.value().teams[0].retreat_time_total_ms == 1000u);
}

TEST_CASE("a simultaneous team's hurt, lost control or death ends only that team's turn", "[realtime]") {
    for (const auto& [start_state, hurts] :
         {std::pair{WormState::IDLE, true}, std::pair{WormState::FLYING, false}, std::pair{WormState::DEAD, false}}) {
        TestMatch match = simultaneous_match({1, 1});
        start(match, 1);
        if (hurts) {
            match.record(2, 1).pending_damage = 5;
        }

        match.record(2, 1).control_state = start_state;
        if (start_state == WormState::DEAD) {
            match.state.settings.hurt_keeps_turn = true;
        }

        update(match);
        CHECK(match.team(2).block.has_turn == 0);
        CHECK_FALSE(realtime_plays(match.state, 2));
        CHECK(match.team(1).block.has_turn == 1);
        CHECK(realtime_plays(match.state, 1));
        CHECK(match.manager().turn.team == 1u);
    }

    // Hurt keeps the turn when the scheme says so.
    TestMatch kept = simultaneous_match({1, 1});
    kept.state.settings.hurt_keeps_turn = true;
    start(kept, 1);
    kept.record(2, 1).pending_damage = 5;
    update(kept);
    CHECK(kept.team(2).block.has_turn == 1);
    CHECK(realtime_plays(kept.state, 2));
}

TEST_CASE("a simultaneous team whose worm's record has no active worm ends its turn", "[realtime]") {
    for (const std::uint32_t active : {0u, 9u}) {
        TestMatch match = simultaneous_match({1, 1});
        start(match, 1);
        team_data(match, 2).active_worm = active;
        update(match);
        CHECK(match.team(2).block.has_turn == 0);
        CHECK(match.team(1).block.has_turn == 1);
    }
}

TEST_CASE("damage to show in a simultaneous window stops one team's worm and is freed again", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.data.teams.teams[2].eliminated = 1;
    match.state.settings.hurt_keeps_turn = true;
    start(match, 1);
    match.record(2, 1).pending_damage = 10;
    match.state.data.frame.physics_countdown = 0;
    match.state.transient.sync.snapshot_taken = 1;
    update(match);
    CHECK(match.state.realtime.value().teams[1].worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    CHECK(match.state.realtime.value().teams[0].worm_turn_ended == 0);
    CHECK(match.team(2).block.has_turn == 1);

    // The next frame frees the worm again, as WA does while its turn goes on.
    update(match);
    CHECK(match.state.realtime.value().teams[1].worm_turn_ended == 0);
    CHECK(match.team(2).block.worm_done == 0);
    CHECK(match.worm(2, 1).block.turn_ending == 0u);
    CHECK(match.state.transient.sync.snapshot_taken == 0u);

    // A worm that still moves, or keeps control of its weapon, waits.
    TestMatch moving = simultaneous_match({1, 1});
    moving.state.settings.hurt_keeps_turn = true;
    start(moving, 1);
    moving.record(2, 1).pending_damage = 10;
    moving.state.data.frame.physics_countdown = 0;
    moving.record(2, 1).turn_running = 1;
    update(moving);
    CHECK(moving.state.realtime.value().teams[1].worm_turn_ended == 0);
    moving.record(2, 1).turn_running = 0;
    moving.record(2, 1).control_state = WormState::PARACHUTE;
    update(moving);
    CHECK(moving.state.realtime.value().teams[1].worm_turn_ended == 0);

    // A team whose turn-end mark or retreat is still set is left alone until it settles.
    TestMatch skipped = simultaneous_match({1, 1, 1});
    skipped.state.data.teams.teams[2].eliminated = 1;
    skipped.state.settings.hurt_keeps_turn = true;
    start(skipped, 1);
    skipped.state.data.frame.physics_countdown = 0;
    skipped.record(2, 1).pending_damage = 10;
    skipped.record(2, 1).turn_running = 1;
    skipped.state.realtime.value().teams[1].retreat_active = 1;
    update(skipped);
    CHECK(skipped.state.realtime.value().teams[1].worm_turn_ended == 0);
    skipped.record(2, 1).turn_running = 0;
    skipped.state.realtime.value().teams[1].retreat_active = 0;
    skipped.state.realtime.value().teams[1].retreat_time_ms = 100;
    update(skipped);
    CHECK(skipped.state.realtime.value().teams[1].worm_turn_ended == 0);
    skipped.state.realtime.value().teams[1].retreat_time_ms = 0;
    skipped.state.realtime.value().teams[1].worm_turn_ended = 1;
    update(skipped);
    CHECK(skipped.state.realtime.value().teams[1].worm_turn_ended == 0);

    // A worm's turn is not freed while its retreat is expired or still runs.
    skipped.record(2, 1).pending_damage = 0;
    skipped.state.realtime.value().teams[1].retreat_expired = 1;
    skipped.team(2).block.busy = 1;
    skipped.state.realtime.value().teams[1].worm_turn_ended = 1;
    update(skipped);
    CHECK(skipped.state.realtime.value().teams[1].worm_turn_ended == 1);
    skipped.state.realtime.value().teams[1].retreat_expired = 0;
    skipped.team(2).block.busy = 0;
    skipped.state.realtime.value().teams[1].retreat_time_ms = 50;
    update(skipped);
    CHECK(skipped.state.realtime.value().teams[1].worm_turn_ended == 1);
}

TEST_CASE("the holder's flags, sync and crate shower run beside the simultaneous teams", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    match.state.data.teams.teams[0].flags = 0x10;
    update(match);
    CHECK(match.state.data.frame.movement_speed == 2u);
    match.state.data.teams.teams[0].flags = 1;
    update(match);
    CHECK(match.state.data.frame.gravity_percent == 50);
    match.state.data.teams.teams[0].flags = 0;
    update(match);
    CHECK(match.state.data.frame.gravity_percent == 100);

    // The holder out of control readies the turn's snapshot.
    match.record(1, 1).control_state = WormState::FLYING;
    match.state.settings.hurt_keeps_turn = true;
    match.state.data.frame.physics_countdown = 1;
    update(match);
    CHECK(match.state.transient.sync.ready == 1u);
}

TEST_CASE("a simultaneous window closes when the round is over", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.data.random.game_state = GameState::PLAYING;
    start(match, 1);
    match.state.data.random.game_state = GameState::OVER;
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK_FALSE(realtime_turn(match.state));
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("a side state stays out of WA's stream and enters the checksum only under WORMHEAD active rules",
          "[realtime]") {
    TestMatch match({2, 1});
    const StateImage without = write_state(match.state);
    const std::uint32_t wa_checksum = match_checksum(match.state);
    CHECK(realtime_checksum(match.state) == 0u);

    // At WA's logic version the side state is not in the stream or checksum.
    enable_realtime(match.state);
    match.state.realtime.value().playing = 0x03;
    match.state.realtime.value().teams[1].fired = 1;
    CHECK(write_state(match.state) == without);
    CHECK(match_checksum(match.state) == wa_checksum);
    CHECK(realtime_checksum(match.state) == 0u);

    // WORMHEAD's logic version without active rules keeps the WA checksum.
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    const StateImage wormhead_stream = write_state(match.state);
    const std::uint32_t wormhead_without = match_checksum(match.state);
    CHECK(match_checksum(match.state) == wormhead_without);
    CHECK(realtime_checksum(match.state) == 0u);

    // Active WORMHEAD rules fold the side state in, deterministically.
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::SETTLE};
    const std::uint32_t with_state = match_checksum(match.state);
    CHECK(with_state != wormhead_without);
    CHECK(match_checksum(match.state) == with_state);
    CHECK(realtime_checksum(match.state) != 0u);
    match.state.realtime.value().teams[1].retreat_time_ms = 20;
    CHECK(match_checksum(match.state) != with_state);
    CHECK(write_state(match.state) == wormhead_stream);

    // No side state adds nothing.
    match.state.realtime.reset();
    const std::uint32_t without_state = match_checksum(match.state);
    CHECK(realtime_checksum(match.state) == 0u);
    CHECK(without_state != with_state);
}

TEST_CASE("a reload keeps the simultaneous side state beside the stream", "[realtime]") {
    TestMatch match({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::SETTLE};
    match.state.realtime = RealtimeState{.playing = 0x03,
                                         .choosing_worm = 0x02,
                                         .ending = 1,
                                         .teams = {RealtimeTeamTurn{.worm_turn_ended = 1,
                                                                    .shot_ended_turn = 1,
                                                                    .fired = 1,
                                                                    .retreat_expired = 1,
                                                                    .retreat_active = 1,
                                                                    .retreat_time_ms = 40,
                                                                    .retreat_time_total_ms = 3000}}};
    const StateImage snapshot = write_state(match.state);
    const std::uint32_t checksum = match_checksum(match.state);
    match.state.data.frame.frame = 99;

    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match.state.data.frame.frame == 0u);
    CHECK(match.state.realtime.value().playing == 0x03);
    CHECK(match.state.realtime.value().teams[0].retreat_time_ms == 40u);
    CHECK(match.state.realtime.value().teams[1].fired == 0);
    CHECK(match_checksum(match.state) == checksum);

    // A match with no side state reloads without it.
    match.state.realtime.reset();
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK_FALSE(match.state.realtime.has_value());
}

TEST_CASE("two teams' scripted commands in one step stay on their own teams", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    const std::vector<Command> keys{
        Command{.id = MessageId::WALK_LEFT, .payload = {1}, .size = 4},
        Command{.id = MessageId::WALK_RIGHT, .payload = {2}, .size = 4},
    };
    LocalInput input;
    input.engine_frame_held = true;
    step(match.state, keys, input);
    CHECK(match.worm(1, 1).block.left_held == 1u);
    CHECK(match.worm(1, 1).block.right_held == 0u);
    CHECK(match.worm(2, 1).block.left_held == 0u);
    CHECK(match.worm(2, 1).block.right_held == 1u);

    // Team 2's weapon used and end turn in one step leave team 1 playing.
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    const std::vector<Command> turn_end{
        Command{.id = MessageId::WEAPON_USED, .payload = {2, 1, 0, 1, 1, 0, 1, 1}, .size = 32},
        Command{.id = MessageId::END_TURN, .payload = {2}, .size = 4},
    };
    step(match.state, turn_end, input);
    CHECK(match.state.realtime.value().teams[1].fired == 1);
    CHECK(match.state.realtime.value().teams[1].shot_ended_turn == 1);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(realtime_plays(match.state, 1));
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("simultaneous windows and checksums repeat deterministically", "[realtime]") {
    const auto play = [] {
        TestMatch match = simultaneous_match({2, 1});
        start(match, 1);
        tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 1, 1});
        tell(match, MessageId::END_TURN, {2});
        tell(match, MessageId::END_TURN, {1});
        update(match);
        match.state.data.frame.physics_countdown = 0;
        update(match);
        return std::pair{write_state(match.state), match_checksum(match.state)};
    };
    const auto first = play();
    const auto second = play();
    CHECK(first.first == second.first);
    CHECK(first.second == second.second);
}

TEST_CASE("sequential WORMHEAD rules keep WA's turn path and stream", "[realtime]") {
    const auto state_after = [](bool sequential_rules) {
        TestMatch match({2, 1});
        match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
        match.state.settings.fixed_wind = true;
        match.state.settings.turn_seconds = 30;
        if (sequential_rules) {
            match.state.wormhead_rules =
                WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
        }

        start(match, 1);
        CHECK_FALSE(match.state.realtime.has_value());
        CHECK(match.team(1).block.has_turn == 1);
        CHECK(match.team(2).block.has_turn == 0);
        tell(match, MessageId::END_TURN);
        CHECK(match.team(1).block.has_turn == 0);
        CHECK(match.team(2).block.has_turn == 0);
        return write_state(match.state);
    };
    CHECK(state_after(true) == state_after(false));
}

TEST_CASE("a side state's equality compares every field", "[realtime]") {
    const RealtimeTeamTurn turn{};
    CHECK(turn == RealtimeTeamTurn{});
    RealtimeTeamTurn changed = turn;
    changed.fired = 1;
    CHECK_FALSE(turn == changed);
    const RealtimeState state{};
    CHECK(state == RealtimeState{});
    RealtimeState other = state;
    other.playing = 1;
    CHECK_FALSE(state == other);
    TestMatch match({1});
    CHECK_FALSE(match.state.realtime.has_value());
    enable_realtime(match.state);
    CHECK(match.state.realtime.has_value());
    match.state.realtime.value().playing = 1;
    enable_realtime(match.state);
    CHECK(match.state.realtime.value().playing == 0);
}

TEST_CASE("settling reads the physics, losing control and each team's pending weapon effects", "[realtime]") {
    TestMatch plain({1});
    CHECK(realtime_settled(plain.state));

    TestMatch match = simultaneous_match({1, 1});
    CHECK(realtime_settled(match.state));
    match.state.data.frame.physics_countdown = 1;
    CHECK_FALSE(realtime_settled(match.state));
    match.state.data.frame.physics_countdown = 0;
    match.state.transient.lose_control_timer = 1;
    CHECK_FALSE(realtime_settled(match.state));
    match.state.transient.lose_control_timer = 0;
    match.team(1).block.busy = 1;
    CHECK_FALSE(realtime_settled(match.state));
    match.team(1).block.busy = 0;
    match.team(2).block.walking_shots = 1;
    CHECK_FALSE(realtime_settled(match.state));
    match.team(2).block.walking_shots = 0;
    match.team(2).block.detonators_out = 1;
    CHECK_FALSE(realtime_settled(match.state));
    match.state.objects.remove(match.teams[1]);
    CHECK(realtime_settled(match.state));
}

TEST_CASE("ending or starting with no live team is harmless", "[realtime]") {
    TestMatch match = simultaneous_match({1});
    // Between turns the manager's turn end and the simultaneous helpers do nothing.
    end_realtime(match);
    CHECK_FALSE(match.state.realtime.has_value());
    start_realtime(match);
    CHECK_FALSE((match.state.realtime.has_value() && realtime_turn(match.state)));

    // A simultaneous team whose turn is already ended is not ended twice.
    start(match, 1);
    CHECK(realtime_plays(match.state, 1));
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_realtime_team(object, delivery, 0);
            end_realtime_team(object, delivery, 7);
            end_realtime_team(object, delivery, 1);
            end_realtime_team(object, delivery, 1);
        }
    });
    CHECK_FALSE(realtime_turn(match.state));
}

TEST_CASE("a round ending with the turn closes a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({1});
    match.state.settings.round_ends_with_turn = true;
    start(match, 1);
    tell(match, MessageId::END_TURN, {1});
    CHECK(match.state.data.random.game_state == GameState::OVER);
}

TEST_CASE("ending a simultaneous team that is not playing does nothing", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::END_TURN, {2});
    end_team(match, 2);
    CHECK(realtime_plays(match.state, 1));
    CHECK_FALSE(realtime_plays(match.state, 2));

    // The holder bounds are checked even if the manager's holder is not one of the six.
    TestMatch zero = simultaneous_match({1, 1});
    start(zero, 1);
    zero.manager().turn.team = 0;
    end_realtime(zero);
    CHECK_FALSE(realtime_turn(zero.state));

    TestMatch high = simultaneous_match({1});
    start(high, 1);
    high.manager().turn.team = 7;
    end_realtime(high);
    CHECK_FALSE(realtime_turn(high.state));
}

TEST_CASE("weapon used branches for simultaneous teams", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.ends_turn = 1;
    weapon.starts_retreat = 1;
    weapon.retreat_time = 3000;
    start(match, 1);

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 71});
    CHECK(noted(match.state, "message WEAPON_USED with a weapon past the table"));
    tell(match, MessageId::WEAPON_USED, {0, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_USED, {7, 1, 0, 1, 1, 0, 0, 1});

    // A playing team's active worm missing from its record leaves the retreat without a worm state.
    team_data(match, 2).active_worm = 0;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 3000u);
    team_data(match, 2).active_worm = 9;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    team_data(match, 2).active_worm = 1;

    // The shot marks: already ended, retreating, shots matching the limit, shots keeping the turn.
    RealtimeTeamTurn& team_turn = match.state.realtime.value().teams[1];
    team_turn.worm_turn_ended = 0;
    team_turn.retreat_active = 1;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(team_turn.worm_turn_ended == 0);
    team_turn.retreat_active = 0;
    tell(match, MessageId::WEAPON_USED, {2, 1, 1, 1, 1, 0, 0, 1});
    CHECK(team_turn.worm_turn_ended == 0);
    match.state.settings.shots_keep_turn = true;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(team_turn.worm_turn_ended == 0);
    match.state.settings.shots_keep_turn = false;
    weapon.ends_turn = 0;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(team_turn.shot_ended_turn == 1);

    // The retreat's readying condition and its snapshot branches.
    weapon.ends_turn = 1;
    weapon.starts_retreat = 0;
    match.state.transient.sync.ready = 0;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.transient.sync.ready == 0);
    weapon.starts_retreat = 1;
    match.manager().turn.cursors.placing_worms = 1;
    match.state.settings.shots_keep_turn = true;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.transient.sync.ready == 1);
    match.state.transient.sync.ready = 0;
    match.manager().turn.cursors.placing_worms = 0;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.transient.sync.ready == 0);
    match.state.settings.shots_keep_turn = false;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 2, 0, 0, 1});
    CHECK(match.state.transient.sync.ready == 0);
    match.state.transient.sync.snapshot_taken = 1;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.transient.sync.ready == 0);
    match.state.transient.sync.snapshot_taken = 0;
    match.state.transient.sync.replaying = 1;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.transient.sync.ready == 0);
    match.state.transient.sync.replaying = 0;

    // A team that is not playing is passed on without changing its state.
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);
}

TEST_CASE("a select worm weapon readying its team's choice in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SELECT_WORM);
    weapon.ends_turn = 0;
    weapon.starts_retreat = 0;
    start(match, 1);
    CHECK(match.state.realtime.value().choosing_worm == 0);

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.realtime.value().choosing_worm == 0x02u);
    CHECK(may_choose_worm(match.state, 2));
    match.state.realtime.value().choosing_worm = 0;
    weapon.type = std::to_underlying(InPlaceType::FIRE_PUNCH);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.realtime.value().choosing_worm == 0);
    weapon.aim_style = AimStyle::AIMED;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.realtime.value().choosing_worm == 0);
}

TEST_CASE("weapon put away branches for simultaneous teams", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.starts_retreat = 1;
    weapon.retreat_time = 3000;
    start(match, 1);

    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, -1});
    CHECK(noted(match.state, "message WEAPON_PUT_AWAY with a weapon past the table"));
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 71});
    tell(match, MessageId::WEAPON_PUT_AWAY, {0, 1, 1});
    tell(match, MessageId::WEAPON_PUT_AWAY, {7, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);

    // A non-retreating weapon starts no retreat.
    weapon.starts_retreat = 0;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);
    weapon.starts_retreat = 1;
    // Shots keeping the turn leave it alone unless the worms are being placed.
    match.state.settings.shots_keep_turn = true;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);
    match.manager().turn.cursors.placing_worms = 1;
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(match.state.realtime.value().teams[0].retreat_active == 1);
    CHECK(match.manager().turn.timer_target == 0u);
    match.state.settings.shots_keep_turn = false;
    match.manager().turn.cursors.placing_worms = 0;

    // A repeated placed weapon keeps its time; a single placed or aimed one does not.
    match.state.realtime.value().teams[1].retreat_time_total_ms = 7000;
    weapon.aim_style = AimStyle::PLACED;
    weapon.type = std::to_underlying(PlacedType::SINGLE);
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 1);
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 3000u);
    match.state.realtime.value().teams[1].retreat_time_total_ms = 7000;
    weapon.aim_style = AimStyle::AIMED;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 3000u);

    // A team's active worm missing from its record leaves the retreat without a worm state.
    match.state.realtime.value().teams[1].retreat_time_total_ms = 7000;
    team_data(match, 2).active_worm = 0;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_time_total_ms == 3000u);
    team_data(match, 2).active_worm = 9;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    team_data(match, 2).active_worm = 1;

    // A team not playing is passed on.
    tell(match, MessageId::END_TURN, {2});
    match.state.realtime.value().teams[1].retreat_active = 0;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.realtime.value().teams[1].retreat_active == 0);
}

TEST_CASE("surrender and weapon choice bounds in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.data.teams.inventories[0].counts[5] = 3;
    start(match, 1);
    tell(match, MessageId::SURRENDER, {0});
    CHECK(match.state.data.teams.teams[0].eliminated == 0u);
    tell(match, MessageId::SELECT_WEAPON, {0, 1, 5, 0});
    tell(match, MessageId::SELECT_WEAPON, {7, 1, 5, 0});
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::NONE);
    tell(match, MessageId::END_TURN, {1});
}

TEST_CASE("next worm branches in a simultaneous window", "[realtime]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    tell(match, MessageId::NEXT_WORM, {0});
    tell(match, MessageId::NEXT_WORM, {7});
    match.state.realtime.value().choosing_worm = 0;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == 2);

    set_worm_choice(match.state, 2, true);
    match.manager().turn.cursors.placing_worms = 1;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == 2);
    match.manager().turn.cursors.placing_worms = 0;

    match.state.data.random.game_state = GameState::FAULT;
    tell(match, MessageId::NEXT_WORM, {1});
    CHECK(match.manager().turn.worm == 2u);
    match.state.data.random.game_state = GameState::PLAYING;

    // A new worm still to be placed leaves the shown camera point alone.
    TestMatch spawn = simultaneous_match({2, 1});
    spawn.state.settings.worm_select = WormSelect::CHOSEN;
    start(spawn, 1);
    spawn.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    const auto x = spawn.manager().turn.active_worm_x;
    const auto y = spawn.manager().turn.active_worm_y;
    tell(spawn, MessageId::NEXT_WORM, {1});
    CHECK(spawn.team(1).block.worm == 1);
    CHECK(spawn.manager().turn.worm == 1u);
    CHECK(spawn.manager().turn.active_worm_x == x);
    CHECK(spawn.manager().turn.active_worm_y == y);

    // A new worm whose object is gone still moves the turn on.
    TestMatch missing = simultaneous_match({2, 1});
    missing.state.settings.worm_select = WormSelect::CHOSEN;
    start(missing, 1);
    missing.state.objects.remove(missing.worm_id(1, 2));
    missing.team(1).block.has_turn = 0;
    team_data(missing, 1).active_worm = 2;
    tell(missing, MessageId::NEXT_WORM, {1});
    CHECK(missing.team(1).block.worm == 1);
    CHECK(missing.manager().turn.worm == 2u);
    CHECK(missing.manager().turn.last_team == 1u);
    CHECK(missing.manager().turn.last_worm == 2u);

    // A new worm whose record has no active worm leaves the turn without one.
    TestMatch empty = simultaneous_match({2, 1});
    empty.state.settings.worm_select = WormSelect::CHOSEN;
    start(empty, 1);
    empty.team(1).block.has_turn = 0;
    team_data(empty, 1).active_worm = 0;
    tell(empty, MessageId::NEXT_WORM, {1});
    CHECK(empty.manager().turn.worm == 0u);
}

TEST_CASE("simultaneous window update branches", "[realtime]") {
    // A frozen or ending timer does not run.
    TestMatch frozen = simultaneous_match({1, 1});
    start(frozen, 1);
    frozen.manager().turn.timer_frozen = 1;
    frozen.manager().turn.turn_time_left_ms = 10000;
    update(frozen);
    CHECK(frozen.manager().turn.turn_time_left_ms == 10000);
    frozen.manager().turn.timer_frozen = 0;
    frozen.state.realtime.value().ending = 1;
    update(frozen);
    CHECK(frozen.manager().turn.turn_time_left_ms == 10000);

    // A frozen timer holds off the time's end too.
    TestMatch frozen_end = simultaneous_match({1, 1});
    start(frozen_end, 1);
    frozen_end.manager().turn.turn_time_left_ms = 0;
    frozen_end.manager().turn.timer_frozen = 1;
    update(frozen_end);
    CHECK(realtime_turn(frozen_end.state));

    // A retreat without a length lasts a frame.
    TestMatch short_retreat = simultaneous_match({1, 1});
    start(short_retreat, 1);
    short_retreat.state.data.frame.physics_countdown = 1;
    short_retreat.state.realtime.value().teams[1].retreat_active = 1;
    short_retreat.state.realtime.value().teams[1].retreat_time_total_ms = 0;
    update(short_retreat);
    CHECK(short_retreat.state.realtime.value().teams[1].retreat_active == 0);
    CHECK(short_retreat.state.realtime.value().teams[1].retreat_time_ms == 1u);

    // A retreat's end with the team object gone is noted and keeps the team playing.
    TestMatch gone = simultaneous_match({1, 1});
    start(gone, 1);
    gone.state.realtime.value().teams[1].retreat_expired = 1;
    gone.state.objects.remove(gone.teams[1]);
    update(gone);
    CHECK(noted(gone.state, "a retreat's end without the team's object"));
    CHECK(realtime_plays(gone.state, 2));

    // With the holder's turn ended, the other team keeps playing.
    TestMatch holder_ended = simultaneous_match({1, 1});
    start(holder_ended, 1);
    tell(holder_ended, MessageId::END_TURN, {1});
    update(holder_ended);
    CHECK_FALSE(realtime_plays(holder_ended.state, 1));
    CHECK(realtime_plays(holder_ended.state, 2));

    // Each sync guard skips the turn's snapshot readier, then the holder out of control sets it.
    TestMatch sync = simultaneous_match({1, 1});
    sync.state.settings.hurt_keeps_turn = true;
    start(sync, 1);
    sync.record(1, 1).control_state = WormState::FLYING;
    sync.state.data.frame.physics_countdown = 1;
    sync.state.transient.sync.replaying = 1;
    update(sync);
    CHECK(sync.state.transient.sync.ready == 0);
    sync.state.transient.sync.replaying = 0;
    sync.state.transient.sync.snapshot_taken = 1;
    update(sync);
    CHECK(sync.state.transient.sync.ready == 0);
    sync.state.transient.sync.snapshot_taken = 0;
    sync.state.transient.sync.ready = 1;
    update(sync);
    CHECK(sync.state.transient.sync.ready == 1);
    sync.state.transient.sync.ready = 0;
    sync.manager().turn.worm = 0;
    update(sync);
    CHECK(sync.state.transient.sync.ready == 0);
    sync.manager().turn.worm = 9;
    update(sync);
    CHECK(sync.state.transient.sync.ready == 0);
    sync.manager().turn.worm = 1;
    update(sync);
    CHECK(sync.state.transient.sync.ready == 1);

    // A crate shower runs for the holder and not for its ended worm.
    TestMatch shower = simultaneous_match({1, 1});
    start(shower, 1);
    shower.manager().turn.crate_shower_left = 1;
    shower.state.data.frame.physics_countdown = 1;
    update(shower);
    shower.manager().turn.crate_shower_left = 1;
    shower.state.realtime.value().teams[0].worm_turn_ended = 1;
    update(shower);
    CHECK(shower.manager().turn.crate_shower_left == 1);

    // A falling dropped crate stops once the physics settles.
    TestMatch drop = simultaneous_match({1, 1});
    start(drop, 1);
    drop.manager().turn.drop_falling = 1;
    drop.state.data.frame.physics_countdown = 1;
    update(drop);
    CHECK(drop.manager().turn.drop_falling == 1);
    drop.state.data.frame.physics_countdown = 0;
    update(drop);
    CHECK(drop.manager().turn.drop_falling == 0);
}

TEST_CASE("time out branches in a simultaneous window", "[realtime]") {
    // Teams not playing, with no active worm, or dead are passed over properly.
    TestMatch match = simultaneous_match({1, 1, 1, 1});
    match.state.settings.retreat_on_timeout = true;
    match.state.data.teams.teams[3].eliminated = 1;
    start(match, 1);
    match.manager().turn.turn_time_left_ms = 0;
    match.record(2, 1).control_state = WormState::DEAD;
    team_data(match, 3).active_worm = 9;
    update(match);
    CHECK(match.state.realtime.value().ending == 1);
    CHECK(match.state.realtime.value().teams[0].retreat_active == 1);
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK_FALSE(realtime_plays(match.state, 3));
    CHECK_FALSE(realtime_plays(match.state, 4));

    // A flung worm gets the shorter retreat.
    TestMatch knocked = simultaneous_match({1});
    knocked.state.settings.retreat_on_timeout = true;
    start(knocked, 1);
    knocked.record(1, 1).control_state = WormState::KNOCKED;
    knocked.manager().turn.turn_time_left_ms = 0;
    update(knocked);
    CHECK(knocked.state.realtime.value().teams[0].retreat_time_total_ms == 1000u);

    // The time's end reads every playing team's worm while looking for one still moving.
    for (const std::uint32_t active : {0u, 9u}) {
        TestMatch waiting = simultaneous_match({1, 1, 1});
        waiting.state.data.teams.teams[2].eliminated = 1;
        start(waiting, 1);
        team_data(waiting, 2).active_worm = active;
        waiting.manager().turn.turn_time_left_ms = 0;
        update(waiting);
        CHECK_FALSE(realtime_turn(waiting.state));
    }

    // One team still moving stops the search and holds the time's end off for the others.
    TestMatch running = simultaneous_match({1, 1, 1});
    start(running, 1);
    running.manager().turn.turn_time_left_ms = 0;
    running.record(1, 1).turn_running = 1;
    update(running);
    CHECK(realtime_turn(running.state));
    CHECK(running.team(1).block.has_turn == 1);
}
