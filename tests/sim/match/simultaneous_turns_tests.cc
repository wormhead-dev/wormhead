// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn window with the SETTLE turn-end policy:
// starting every team in play, each team's own turn end and weapon messages,
// settling before the next window, and the side state kept out of WA's stream
// and checksum apart from WORMHEAD's active rules.
#include <manager/event_listener.hh>
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/simultaneous_turns.hh>
#include <objects/crate.hh>
#include <objects/fire.hh>
#include <objects/mine.hh>
#include <objects/oil_drum.hh>
#include <turn/attack_binding.hh>
#include <turn/attack_scope.hh>
#include <turn/shot_policy.hh>
#include <turn/team_turn_policy.hh>
#include <turn/turn_flow_policy.hh>
#include <turn/turn_policy.hh>
#include <weapons/arrow.hh>
#include <weapons/dragon_ball.hh>
#include <weapons/melee.hh>
#include <weapons/projectile.hh>
#include <weapons/weapon_settings.hh>
#include <world/entities.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_bungee.hh>
#include <worms/worm_kamikaze.hh>
#include <worms/worm_parachute.hh>
#include <worms/worm_rope.hh>
#include <worms/worm_weapons.hh>

#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/match.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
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

void start_window(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            start_simultaneous_turns(object, delivery);
        }
    });
}

void end_window(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_simultaneous_turns(object, delivery);
        }
    });
}

void end_team(TestMatch& match, std::uint32_t team) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_simultaneous_team(object, delivery, team);
        }
    });
}

void configure_simultaneous(TestMatch& match, std::size_t team_count) {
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
    turn.scheduler_team_count = static_cast<std::uint32_t>(team_count);
    for (std::uint32_t team = 1; team <= team_count; ++team) {
        turn.cursors.teams[team - 1] = team;
    }

    // A plain test weapon's ammo: tests that need another count change it.
    for (AllianceInventory& inventory : match.state.data.teams.inventories) {
        inventory.counts[weapon_index(Weapon::BAZOOKA)] = 10;
    }
}

TestMatch simultaneous_match(std::initializer_list<int> worms) {
    TestMatch match(worms);
    configure_simultaneous(match, worms.size());
    return match;
}

// A map with a drop point for the crate shower: the landscape's ground, a
// launcher for the crate's bag and one weapon in the shower's random bag.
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

bool active(TestMatch& match, std::uint32_t team) {
    return simultaneous_plays(match.state, team) && match.team(team).block.has_turn != 0;
}

// Whether two saved matches have the same bytes in the original game's stream,
// whatever WORMHEAD keeps beside it.
bool same_stream(const StateImage& left, const StateImage& right) {
    return left.hashed == right.hashed && left.unhashed == right.unhashed;
}

}  // namespace

TEST_CASE("simultaneous turns start every team in play in one window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({2, 1, 1});
    match.state.data.teams.teams[2].eliminated = 1;
    start(match, 1);

    CHECK(simultaneous_active(match.state));
    CHECK(simultaneous_turn(match.state));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.state.simultaneous_turns.has_value());
    CHECK(match.state.simultaneous_turns.value().playing == 0x03u);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));
    CHECK_FALSE(simultaneous_plays(match.state, 3));
    CHECK_FALSE(simultaneous_plays(match.state, 0));
    CHECK_FALSE(simultaneous_plays(match.state, 7));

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

TEST_CASE("a simultaneous window starts only when its rules are active and no worms wait to be placed",
          "[simultaneous turns]") {
    // WA's path has no side state and starts only the holder.
    TestMatch wa({1, 1});
    wa.state.settings.fixed_wind = true;
    start(wa, 1);
    CHECK_FALSE(simultaneous_active(wa.state));
    CHECK_FALSE(wa.state.simultaneous_turns.has_value());
    CHECK(wa.team(1).block.has_turn == 1);
    CHECK(wa.team(2).block.has_turn == 0);

    // A WORMHEAD game with no active rule stays on WA's path.
    TestMatch plain({1, 1});
    plain.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    plain.state.settings.fixed_wind = true;
    plain.state.wormhead_rules = WormheadRules{};
    start(plain, 1);
    CHECK_FALSE(simultaneous_active(plain.state));
    CHECK_FALSE(plain.state.simultaneous_turns.has_value());
    CHECK(plain.team(2).block.has_turn == 0);

    // Sequential rules keep simultaneous mode inactive with no side state.
    TestMatch sequential_immediate({1, 1});
    sequential_immediate.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    sequential_immediate.state.settings.fixed_wind = true;
    sequential_immediate.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    start(sequential_immediate, 1);
    CHECK_FALSE(simultaneous_active(sequential_immediate.state));
    CHECK_FALSE(sequential_immediate.state.simultaneous_turns.has_value());
    CHECK(sequential_immediate.team(2).block.has_turn == 0);

    // Simultaneous turns with IMMEDIATE still run simultaneous windows.
    TestMatch simultaneous_immediate({1, 1});
    simultaneous_immediate.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    simultaneous_immediate.state.settings.fixed_wind = true;
    simultaneous_immediate.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    start(simultaneous_immediate, 1);
    CHECK(simultaneous_active(simultaneous_immediate.state));
    CHECK(immediate_turn_end(simultaneous_immediate.state));
    CHECK(simultaneous_immediate.state.simultaneous_turns.has_value());
    CHECK(simultaneous_immediate.team(2).block.has_turn == 1);

    // Worms waiting to be placed keep WA's one-team placement turn.
    TestMatch placing = simultaneous_match({1, 1});
    enable_simultaneous_turns(placing.state);
    placing.state.simultaneous_turns.value().playing = 0x03;
    placing.manager().turn.cursors.placing_worms = 1;
    start(placing, 1);
    CHECK_FALSE(simultaneous_turn(placing.state));
    CHECK(placing.state.simultaneous_turns.value().playing == 0);
    CHECK(placing.team(2).block.has_turn == 0);

    // No team to start, and a game already faulted, leave no window.
    TestMatch no_team = simultaneous_match({1});
    no_team.manager().turn.team = 0;
    start_window(no_team);
    CHECK_FALSE((no_team.state.simultaneous_turns.has_value() && simultaneous_turn(no_team.state)));

    TestMatch faulted = simultaneous_match({1, 1});
    faulted.state.data.random.game_state = GameState::FAULT;
    start_window(faulted);
    CHECK_FALSE(faulted.state.simultaneous_turns.has_value());

    // A fault during a start clears a kept side state's window.
    enable_simultaneous_turns(faulted.state);
    faulted.state.simultaneous_turns.value().playing = 0x03;
    faulted.state.simultaneous_turns.value().choosing_worm = 0x02;
    faulted.state.simultaneous_turns.value().ending = 1;
    faulted.manager().turn.team = 1;
    start_window(faulted);
    CHECK(faulted.state.simultaneous_turns.value().playing == 0);
    CHECK(faulted.state.simultaneous_turns.value().choosing_worm == 0);
    CHECK(faulted.state.simultaneous_turns.value().ending == 0);
}

TEST_CASE("another team whose worm's object is missing stops the simultaneous window at once", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.objects.remove(match.worm_id(2, 1));
    start(match, 1);
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.state.simultaneous_turns.value().playing == 0x01u);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
}

TEST_CASE("a team whose worms are out or passive does not start a simultaneous turn", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.settings.roster[1].passive = 1;
    match.state.data.teams.teams[2].worm_count = 0;
    start(match, 1);
    CHECK(match.state.simultaneous_turns.value().playing == 0x01u);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
}

TEST_CASE("a team may choose its worm in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    CHECK(match.state.settings.worm_select == WormSelect::CHOSEN);
    CHECK(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));
    CHECK(match.state.simultaneous_turns.value().choosing_worm == 0x02u);
    CHECK(match.state.data.frame.worm_select == 1u);

    // The holder's choice uses WA's frame flag; another team's its own bit.
    set_worm_choice(match.state, 1, false);
    CHECK_FALSE(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));
    set_worm_choice(match.state, 1, true);
    CHECK(may_choose_worm(match.state, 1));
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

TEST_CASE("an ended holder may not choose its worm while the simultaneous window continues", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    CHECK(match.state.data.frame.worm_select == 1u);
    CHECK(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));

    tell(match, MessageId::END_TURN, {1});
    CHECK_FALSE(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));
    CHECK_FALSE(may_choose_worm(match.state, 1));
    CHECK(may_choose_worm(match.state, 2));

    const auto holder_worm = match.team(1).block.worm;
    tell(match, MessageId::NEXT_WORM, {1});
    CHECK(match.team(1).block.worm == holder_worm);
    const auto team2_worm = match.team(2).block.worm;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm != team2_worm);
}

TEST_CASE("a team's end turn ends only its turn in a simultaneous window", "[simultaneous turns]") {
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
    CHECK(simultaneous_plays(match.state, 1));
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.turn_end_phase == 0u);
    CHECK(match.state.simultaneous_turns.value().teams[1].shot_ended_turn == 0);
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
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.state.simultaneous_turns.value().playing == 0);
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.worm == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
    CHECK(match.state.data.frame.turn_team == 0u);
    CHECK_FALSE(simultaneous_plays(match.state, 1));
    CHECK_FALSE(simultaneous_plays(match.state, 0));
    CHECK_FALSE(simultaneous_plays(match.state, 7));
}

TEST_CASE("the holder's end turn leaves the rest of the simultaneous window playing", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    start(match, 1);
    tell(match, MessageId::END_TURN, {1});
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(simultaneous_plays(match.state, 2));
    CHECK(simultaneous_plays(match.state, 3));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.turn_end_phase == 0u);

    // The manager's whole-turn end closes the remaining teams and the window.
    end_window(match);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
}

TEST_CASE("a simultaneous window's next turn waits for physics and pending actions to settle", "[simultaneous turns]") {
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
    CHECK(simultaneous_turn(match.state));
    CHECK(active(match, 1));
    CHECK(active(match, 2));
}

TEST_CASE("a weapon used and put away for one team leaves the holder's turn alone in a simultaneous window",
          "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 1;
    match.state.setup.weapons[1].retreat_time = 3000;
    start(match, 1);
    match.state.data.teams.teams[0].flags = 0xF;
    match.state.data.teams.teams[1].flags = 0xF;

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].shot_ended_turn == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 3000u);
    CHECK(match.state.simultaneous_turns.value().teams[0].fired == 0);
    CHECK(match.state.simultaneous_turns.value().teams[0].shot_ended_turn == 0);
    CHECK(match.state.simultaneous_turns.value().teams[0].worm_turn_ended == 0);
    CHECK(match.state.data.teams.teams[1].flags == 0x7u);
    CHECK(match.state.data.teams.teams[0].flags == 0xFu);
    // A repeat pending keeps the retreat time it had.
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 3000u);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    CHECK(match.team(2).block.ammo_owed == 1);
    CHECK(match.team(1).block.worm_done == 0);
    CHECK(match.team(1).block.ammo_owed == 0);
    CHECK(match.manager().turn.worm_turn_ended == 0u);
    CHECK(match.manager().turn.fired == 0u);

    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 0);
    CHECK(match.manager().turn.retreat_active == 0u);
    CHECK(match.team(2).block.ammo_owed == 0);

    // The team's retreat starts once its worm's move is over.
    match.state.data.frame.physics_countdown = 0;
    match.team(2).block.weapon_choice_open = 1;
    match.record(2, 1).turn_running = 1;
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_ms == 0u);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    match.record(2, 1).turn_running = 0;
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 0);
    CHECK(match.worm(2, 1).block.turn_ending == 0u);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_ms == 3000u);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_expired == 0);
    CHECK(match.team(2).block.weapon_choice_open == 0);
    CHECK(match.team(2).block.reselect_blocked == 1);
    CHECK(match.team(1).block.reselect_blocked == 0);
    CHECK(match.worm(2, 1).block.charge_suspended == 1u);
    CHECK(match.worm(1, 1).block.charge_suspended == 0u);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(match.team(1).block.has_turn == 1);

    // The retreat's movement is allowed.
    tell(match, MessageId::WALK_LEFT, {2});
    CHECK(match.worm(2, 1).block.left_held == 1u);

    // Its retreat counts down and its worm is done at zero.
    match.state.simultaneous_turns.value().teams[1].retreat_time_ms = 40;
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_ms == 20u);
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_ms == 0u);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_expired == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 1);

    // The team's weapon still running holds the team's turn open.
    match.state.data.frame.physics_countdown = 0;
    match.team(2).block.busy = 1;
    update(match);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(simultaneous_plays(match.state, 2));
    match.team(2).block.busy = 0;
    update(match);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("a retreat refuses firing while keeping a selected usable weapon", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].aim_style = AimStyle::AIMED;
    match.state.setup.weapons[1].type = std::to_underlying(AimedType::BAZOOKA);
    match.state.setup.weapons[1].shot_limit = 1;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::BAZOOKA)] = 2;
    start(match, 1);
    const std::uint32_t active = team_data(match, 2).active_worm;
    REQUIRE(active >= 1);
    REQUIRE(active <= 8);
    match.team(2).block.weapon = Weapon::BAZOOKA;
    match.worm(2, active).block.weapon = 1;
    match.worm(2, active).block.shot_limit = 1;
    match.worm(2, active).block.active = 1;

    // Outside its retreat the selected weapon fires.
    tell(match, MessageId::FIRE, {2});
    CHECK(match.worm(2, active).block.shots == 1u);
    CHECK(match.team(2).block.weapon == Weapon::BAZOOKA);
    CHECK(match.worm(2, active).block.weapon == 1u);

    // The retreat refuses the same key without clearing the selection.
    match.state.simultaneous_turns.value().teams[1].retreat_time_ms = 3000;
    tell(match, MessageId::FIRE, {2});
    CHECK(match.worm(2, active).block.shots == 1u);
    CHECK(match.team(2).block.weapon == Weapon::BAZOOKA);
    CHECK(match.worm(2, active).block.weapon == 1u);
}

TEST_CASE("weapon messages from a team outside the simultaneous window leave it alone", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {7, 1, 0, 1, 1, 0, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 0);
    CHECK(match.state.simultaneous_turns.value().teams[0].fired == 0);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 1, -1});
    CHECK(noted(match.state, "message WEAPON_USED with a weapon past the table"));

    tell(match, MessageId::WEAPON_PUT_AWAY, {7, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 71});
    CHECK(noted(match.state, "message WEAPON_PUT_AWAY with a weapon past the table"));
}

TEST_CASE("a repeated placed weapon keeps its retreat in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.starts_retreat = 1;
    weapon.aim_style = AimStyle::PLACED;
    weapon.type = std::to_underlying(PlacedType::REPEATED);
    match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms = 7000;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 7000u);

    // Shots keeping the turn, or worms being placed, leave the retreat due at once.
    match.state.settings.shots_keep_turn = true;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 0);
    match.state.settings.shots_keep_turn = false;
    match.manager().turn.cursors.placing_worms = 1;
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 1);
}

TEST_CASE("a selected weapon during one team's retreat is refused in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    match.state.data.teams.inventories[0].counts[5] = 3;
    match.state.data.teams.inventories[1].counts[5] = 3;
    match.team(1).block.weapon_choice_open = 1;
    match.team(2).block.weapon_choice_open = 1;

    // The same selection succeeds for team 2 while its retreat is not running.
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(match.worm(2, 1).block.weapon == static_cast<std::uint32_t>(std::to_underlying(Weapon::SHEEP_LAUNCHER)));
    CHECK(match.state.data.teams.inventories[1].counts[5] == 3);

    // With the choice open and the ammunition still there, the retreat alone
    // now refuses it.
    match.team(2).block.weapon = Weapon::NONE;
    match.worm(2, 1).block.weapon = 0;
    match.state.simultaneous_turns.value().teams[1].retreat_active = 1;
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::NONE);
    CHECK(match.worm(2, 1).block.weapon == 0u);

    // An expired retreat refuses it too.
    match.state.simultaneous_turns.value().teams[1].retreat_active = 0;
    match.state.simultaneous_turns.value().teams[1].retreat_expired = 1;
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::NONE);
    CHECK(match.worm(2, 1).block.weapon == 0u);

    // A running retreat refuses it as well.
    match.state.simultaneous_turns.value().teams[1].retreat_expired = 0;
    match.state.simultaneous_turns.value().teams[1].retreat_time_ms = 3000;
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::NONE);
    CHECK(match.worm(2, 1).block.weapon == 0u);
    match.state.simultaneous_turns.value().teams[1].retreat_time_ms = 0;

    tell(match, MessageId::SELECT_WEAPON, {1, 1, 5, 0});
    CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);
    tell(match, MessageId::SELECT_WEAPON, {7, 1, 5, 0});
    CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);
}

TEST_CASE("a simultaneous window's next worm choice moves only that team's worm", "[simultaneous turns]") {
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

TEST_CASE("a key on one team clears only its worm choice in a simultaneous window", "[simultaneous turns]") {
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

TEST_CASE("a team's surrender in a simultaneous window ends only its own turn", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::SURRENDER, {2});
    CHECK(match.state.data.teams.teams[1].eliminated == 1u);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.state.data.frame.physics_countdown == 12);

    tell(match, MessageId::SURRENDER, {2});
    CHECK(match.team(1).block.has_turn == 1);
    tell(match, MessageId::SURRENDER, {7});
    CHECK(match.team(1).block.has_turn == 1);
}

TEST_CASE("the simultaneous window's time running out ends every team's turn", "[simultaneous turns]") {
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
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
}

TEST_CASE("with a retreat on timeout every team in a simultaneous window gets its timeout", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.settings.retreat_on_timeout = true;
    start(match, 1);
    match.manager().turn.turn_time_left_ms = 0;
    match.record(2, 1).control_state = WormState::DEAD;
    team_data(match, 3).active_worm = 0;
    update(match);

    CHECK(match.state.simultaneous_turns.value().ending == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_total_ms == 3000u);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK_FALSE(simultaneous_plays(match.state, 3));
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    CHECK(match.manager().turn.timer_target == 0u);

    // The retreat runs, ends the team's turn, and closes the window.
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_ms == 3000u);
    match.state.simultaneous_turns.value().teams[0].retreat_time_ms = 20;
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_ms == 0u);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_expired == 1);
    update(match);
    CHECK(match.team(1).block.has_turn == 0);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("with a retreat on timeout a team keeping control gets the shorter retreat", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1});
    match.state.settings.retreat_on_timeout = true;
    start(match, 1);
    match.record(1, 1).control_state = WormState::JET_PACK;
    match.manager().turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_total_ms == 1000u);
}

TEST_CASE("a simultaneous team's hurt, lost control or death ends only that team's turn", "[simultaneous turns]") {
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
        CHECK_FALSE(simultaneous_plays(match.state, 2));
        CHECK(match.team(1).block.has_turn == 1);
        CHECK(simultaneous_plays(match.state, 1));
        CHECK(match.manager().turn.team == 1u);
    }

    // Hurt keeps the turn when the scheme says so.
    TestMatch kept = simultaneous_match({1, 1});
    kept.state.settings.hurt_keeps_turn = true;
    start(kept, 1);
    kept.record(2, 1).pending_damage = 5;
    update(kept);
    CHECK(kept.team(2).block.has_turn == 1);
    CHECK(simultaneous_plays(kept.state, 2));
}

TEST_CASE("a simultaneous team whose worm's record has no active worm ends its turn", "[simultaneous turns]") {
    for (const std::uint32_t active : {0u, 9u}) {
        TestMatch match = simultaneous_match({1, 1});
        start(match, 1);
        team_data(match, 2).active_worm = active;
        update(match);
        CHECK(match.team(2).block.has_turn == 0);
        CHECK(match.team(1).block.has_turn == 1);
    }
}

TEST_CASE("damage to show in a simultaneous window stops one team's worm and is freed again", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.data.teams.teams[2].eliminated = 1;
    match.state.settings.hurt_keeps_turn = true;
    start(match, 1);
    match.record(2, 1).pending_damage = 10;
    match.state.data.frame.physics_countdown = 0;
    match.state.transient.sync.snapshot_taken = 1;
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    CHECK(match.state.simultaneous_turns.value().teams[0].worm_turn_ended == 0);
    CHECK(match.team(2).block.has_turn == 1);
    // Its damage showed and was consumed before it is freed.
    CHECK(match.record(2, 1).pending_damage == 0u);

    // The next frame frees the worm again, as WA does while its turn goes on.
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);
    CHECK(match.team(2).block.worm_done == 0);
    CHECK(match.worm(2, 1).block.turn_ending == 0u);
    CHECK(match.state.transient.sync.snapshot_taken == 0u);

    // A further frame leaves the worm free and the damage settled.
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);
    CHECK(match.team(2).block.worm_done == 0);
    CHECK(match.worm(2, 1).block.turn_ending == 0u);
    CHECK(match.record(2, 1).pending_damage == 0u);
    CHECK(simultaneous_plays(match.state, 2));
    CHECK(match.team(2).block.has_turn == 1);

    // A worm left without health is paused but never freed back to control.
    TestMatch zero = simultaneous_match({1, 1, 1});
    zero.state.settings.hurt_keeps_turn = true;
    start(zero, 1);
    zero.record(2, 1).health = 0;
    zero.record(2, 1).pending_damage = 10;
    zero.state.data.frame.physics_countdown = 0;
    update(zero);
    CHECK(zero.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(zero.record(2, 1).pending_damage == 0u);
    update(zero);
    CHECK(zero.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(zero.team(2).block.worm_done == 1);
    CHECK(zero.worm(2, 1).block.turn_ending == 1u);
    update(zero);
    CHECK(zero.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    CHECK(zero.team(2).block.worm_done == 1);
    CHECK(zero.worm(2, 1).block.turn_ending == 1u);

    // A worm that still moves, or keeps control of its weapon, waits.
    TestMatch moving = simultaneous_match({1, 1});
    moving.state.settings.hurt_keeps_turn = true;
    start(moving, 1);
    moving.record(2, 1).pending_damage = 10;
    moving.state.data.frame.physics_countdown = 0;
    moving.record(2, 1).turn_running = 1;
    update(moving);
    CHECK(moving.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);
    moving.record(2, 1).turn_running = 0;
    moving.record(2, 1).control_state = WormState::PARACHUTE;
    update(moving);
    CHECK(moving.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);

    // A team whose turn-end mark or retreat is still set is left alone until it settles.
    TestMatch skipped = simultaneous_match({1, 1, 1});
    skipped.state.data.teams.teams[2].eliminated = 1;
    skipped.state.settings.hurt_keeps_turn = true;
    start(skipped, 1);
    skipped.state.data.frame.physics_countdown = 0;
    skipped.record(2, 1).pending_damage = 10;
    skipped.record(2, 1).turn_running = 1;
    skipped.state.simultaneous_turns.value().teams[1].retreat_active = 1;
    update(skipped);
    CHECK(skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);
    skipped.record(2, 1).turn_running = 0;
    skipped.state.simultaneous_turns.value().teams[1].retreat_active = 0;
    skipped.state.simultaneous_turns.value().teams[1].retreat_time_ms = 100;
    update(skipped);
    CHECK(skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);
    skipped.state.simultaneous_turns.value().teams[1].retreat_time_ms = 0;
    skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended = 1;
    update(skipped);
    CHECK(skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended == 0);

    // A worm's turn is not freed while its retreat is expired or still runs.
    skipped.record(2, 1).pending_damage = 0;
    skipped.state.simultaneous_turns.value().teams[1].retreat_expired = 1;
    skipped.team(2).block.busy = 1;
    skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended = 1;
    update(skipped);
    CHECK(skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
    skipped.state.simultaneous_turns.value().teams[1].retreat_expired = 0;
    skipped.team(2).block.busy = 0;
    skipped.state.simultaneous_turns.value().teams[1].retreat_time_ms = 50;
    update(skipped);
    CHECK(skipped.state.simultaneous_turns.value().teams[1].worm_turn_ended == 1);
}

TEST_CASE("the holder's flags, sync and crate shower run beside the simultaneous teams", "[simultaneous turns]") {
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

TEST_CASE("a simultaneous window closes when the round is over", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.data.random.game_state = GameState::PLAYING;
    start(match, 1);
    match.state.data.random.game_state = GameState::OVER;
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("a side state stays out of WA's stream and enters the checksum only under WORMHEAD active rules",
          "[simultaneous turns]") {
    TestMatch match({2, 1});
    const StateImage without = write_state(match.state);
    const std::uint32_t wa_checksum = match_checksum(match.state);
    CHECK(simultaneous_checksum(match.state) == 0u);

    // At WA's logic version the side state is not in the stream or checksum.
    enable_simultaneous_turns(match.state);
    match.state.simultaneous_turns.value().playing = 0x03;
    match.state.simultaneous_turns.value().teams[1].fired = 1;
    CHECK(same_stream(write_state(match.state), without));
    CHECK(match_checksum(match.state) == wa_checksum);
    CHECK(simultaneous_checksum(match.state) == 0u);

    // WORMHEAD's logic version without active rules keeps the WA checksum.
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    const StateImage wormhead_stream = write_state(match.state);
    const std::uint32_t wormhead_without = match_checksum(match.state);
    CHECK(match_checksum(match.state) == wormhead_without);
    CHECK(simultaneous_checksum(match.state) == 0u);

    // Active WORMHEAD rules fold the side state in, deterministically.
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::SETTLE};
    const std::uint32_t with_state = match_checksum(match.state);
    CHECK(with_state != wormhead_without);
    CHECK(match_checksum(match.state) == with_state);
    CHECK(simultaneous_checksum(match.state) != 0u);
    match.state.simultaneous_turns.value().teams[1].retreat_time_ms = 20;
    CHECK(match_checksum(match.state) != with_state);
    CHECK(same_stream(write_state(match.state), wormhead_stream));

    // Every side-state field is in the checksum: each changes it alone while
    // the WA stream stays identical.
    match.state.simultaneous_turns.value() = SimultaneousTurnState{.playing = 0x03};
    const std::uint32_t base_checksum = match_checksum(match.state);
    const std::uint32_t base_side = simultaneous_checksum(match.state);
    const auto field_changes_checksum = [&](auto change) {
        SimultaneousTurnState& side = match.state.simultaneous_turns.value();
        const SimultaneousTurnState saved = side;
        change(side);
        CHECK(match_checksum(match.state) != base_checksum);
        CHECK(simultaneous_checksum(match.state) != base_side);
        CHECK(same_stream(write_state(match.state), wormhead_stream));
        side = saved;
    };
    field_changes_checksum([](SimultaneousTurnState& value) { value.playing = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.choosing_worm = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.ending = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.expired = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.source_team = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.source_worm = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.source_shot = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.source_depth = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.crate_shower_team = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.attack_worm = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.attack_team = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.attack_environmental = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.source_environmental = 1; });
    field_changes_checksum([](SimultaneousTurnState& value) { value.window_start_frame = 1; });
    const auto team_field_changes_checksum = [&](auto change) {
        for (std::size_t slot = 0; slot < SIMULTANEOUS_TEAM_SLOTS; ++slot) {
            field_changes_checksum([&](SimultaneousTurnState& value) { change(value.teams[slot]); });
        }
    };
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.worm_turn_ended = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.shot_ended_turn = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.fired = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.retreat_expired = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.retreat_active = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.reserved_weapon = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.worm = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.shooter_worm = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.retreat_time_ms = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.retreat_time_total_ms = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.damage_dealt = 1; });
    team_field_changes_checksum([](SimultaneousTeamTurn& value) { value.kills = 1; });
    for (std::size_t slot = 0; slot < SIMULTANEOUS_TEAM_SLOTS; ++slot) {
        for (std::size_t worm = 0; worm < 8; ++worm) {
            field_changes_checksum(
                [&](SimultaneousTurnState& value) { value.teams[slot].turn_damage_dealt[worm] = 1; });
            field_changes_checksum([&](SimultaneousTurnState& value) { value.teams[slot].turn_kills[worm] = 1; });
        }

        field_changes_checksum(
            [&](SimultaneousTurnState& value) { value.teams[slot].shots.push_back(SimultaneousShot{}); });
        field_changes_checksum(
            [&](SimultaneousTurnState& value) { value.teams[slot].shots.push_back(SimultaneousShot{.worm = 1}); });
        field_changes_checksum(
            [&](SimultaneousTurnState& value) { value.teams[slot].shots.push_back(SimultaneousShot{.resolved = 1}); });
        field_changes_checksum(
            [&](SimultaneousTurnState& value) { value.teams[slot].shots.push_back(SimultaneousShot{.finalized = 1}); });
        field_changes_checksum([&](SimultaneousTurnState& value) {
            value.teams[slot].shots.push_back(SimultaneousShot{.damage_dealt = 1});
        });
        field_changes_checksum(
            [&](SimultaneousTurnState& value) { value.teams[slot].shots.push_back(SimultaneousShot{.kills = 1}); });
        field_changes_checksum([&](SimultaneousTurnState& value) {
            value.teams[slot].shots.push_back(SimultaneousShot{});
            value.teams[slot].shots.push_back(SimultaneousShot{});
        });
    }

    // No side state adds nothing.
    match.state.simultaneous_turns.reset();
    const std::uint32_t without_state = match_checksum(match.state);
    CHECK(simultaneous_checksum(match.state) == 0u);
    CHECK(without_state != with_state);
}

TEST_CASE("a reload restores the simultaneous side state saved with the snapshot", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({2, 1});
    start(match, 1);
    SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    state.choosing_worm = 0x02;
    state.ending = 1;
    state.expired = 1;
    state.source_team = 2;
    state.source_worm = 1;
    state.source_shot = 1;
    state.source_depth = 2;
    state.source_environmental = 1;
    state.attack_worm = 1;
    state.attack_team = 2;
    state.attack_environmental = 1;
    state.window_start_frame = 42;
    state.crate_shower_team = 2;
    state.teams[0] = SimultaneousTeamTurn{.worm_turn_ended = 1,
                                          .shot_ended_turn = 1,
                                          .fired = 1,
                                          .retreat_expired = 1,
                                          .retreat_active = 1,
                                          .reserved_weapon = 5,
                                          .worm = 2,
                                          .shooter_worm = 1,
                                          .retreat_time_ms = 40,
                                          .retreat_time_total_ms = 3000,
                                          .damage_dealt = 30,
                                          .kills = 1};
    state.teams[1] = SimultaneousTeamTurn{.worm_turn_ended = 1,
                                          .shot_ended_turn = 1,
                                          .reserved_weapon = 1,
                                          .worm = 1,
                                          .shooter_worm = 1,
                                          .retreat_time_ms = 60,
                                          .retreat_time_total_ms = 2500};
    state.teams[0].shots.push_back(SimultaneousShot{.worm = 1, .resolved = 1, .damage_dealt = 30, .kills = 1});
    const SimultaneousTurnState saved = state;
    const auto team2_worm = team_data(match, 2).active_worm;
    const StateImage snapshot = write_state(match.state);
    const std::uint32_t checksum = match_checksum(match.state);
    CHECK(snapshot.simultaneous_turns == saved);
    StateImage without_turns = snapshot;
    without_turns.simultaneous_turns.reset();
    CHECK(same_stream(without_turns, snapshot));
    CHECK_FALSE(without_turns == snapshot);
    StateImage other_hashed = snapshot;
    other_hashed.hashed.push_back(0);
    CHECK_FALSE(other_hashed == snapshot);
    StateImage other_unhashed = snapshot;
    other_unhashed.unhashed.push_back(0);
    CHECK_FALSE(other_unhashed == snapshot);

    // End team 2 and change the retreats and reservations since the snapshot.
    end_team(match, 2);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    state.teams[0] = SimultaneousTeamTurn{.worm = 1, .shooter_worm = 2};
    state.teams[1].reserved_weapon = 0;
    state.crate_shower_team = 0;
    CHECK(match.state.simultaneous_turns.value() != saved);

    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match.state.simultaneous_turns.value() == saved);
    CHECK(match.state.simultaneous_turns.value().playing == 0x03);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_ms == 40u);
    CHECK(match.state.simultaneous_turns.value().teams[0].reserved_weapon == 5);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_ms == 60u);
    CHECK(match.state.simultaneous_turns.value().teams[1].reserved_weapon == 1);
    CHECK(match.state.simultaneous_turns.value().crate_shower_team == 2u);
    CHECK(match.state.simultaneous_turns.value().source_environmental == 1);
    CHECK(match.state.simultaneous_turns.value().attack_worm == 1);
    CHECK(match.state.simultaneous_turns.value().attack_team == 2);
    CHECK(match.state.simultaneous_turns.value().attack_environmental == 1);
    CHECK(match.state.simultaneous_turns.value().window_start_frame == 42);
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(team_data(match, 2).active_worm == team2_worm);
    CHECK(match_checksum(match.state) == checksum);
    CHECK(write_state(match.state) == snapshot);

    // The snapshot still carries its side state when the live match has none.
    match.state.simultaneous_turns.reset();
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match.state.simultaneous_turns.value() == saved);

    // A snapshot saved without side state restores without it.
    match.state.simultaneous_turns.reset();
    const StateImage no_state = write_state(match.state);
    match.state.simultaneous_turns = saved;
    REQUIRE_FALSE(reload(match.state, no_state).has_value());
    CHECK_FALSE(match.state.simultaneous_turns.has_value());
}

TEST_CASE("two teams' scripted commands in one step stay on their own teams", "[simultaneous turns]") {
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
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].shot_ended_turn == 1);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.manager().turn.team == 1u);
}

TEST_CASE("simultaneous windows and checksums repeat deterministically", "[simultaneous turns]") {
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

TEST_CASE("sequential WORMHEAD rules keep WA's turn path and stream", "[simultaneous turns]") {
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
        CHECK_FALSE(match.state.simultaneous_turns.has_value());
        CHECK(match.team(1).block.has_turn == 1);
        CHECK(match.team(2).block.has_turn == 0);
        tell(match, MessageId::END_TURN);
        CHECK(match.team(1).block.has_turn == 0);
        CHECK(match.team(2).block.has_turn == 0);
        return write_state(match.state);
    };
    CHECK(state_after(true) == state_after(false));
}

TEST_CASE("sequential Settle keeps WA's multiple-shot path and stats", "[simultaneous turns]") {
    const auto state_after = [](bool sequential_rules) {
        TestMatch match({1, 2, 1});
        match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
        match.state.settings.fixed_wind = true;
        match.state.settings.turn_seconds = 30;
        match.state.settings.shots_keep_turn = true;
        match.state.setup.weapons[1].ends_turn = 1;
        match.state.setup.weapons[1].starts_retreat = 0;
        match.state.data.teams.inventories[0].counts[weapon_index(Weapon::BAZOOKA)] = 3;
        if (sequential_rules) {
            match.state.wormhead_rules =
                WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::SETTLE};
        }

        start(match, 1);
        CHECK_FALSE(match.state.simultaneous_turns.has_value());
        CHECK_FALSE(simultaneous_turn(match.state));
        const std::uint32_t worm = team_data(match, 1).active_worm;
        REQUIRE(worm == 1);
        match.record(2, 1).health = 0;
        match.record(3, 1).health = 0;
        tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
        tell(match, MessageId::HEALTH_LOST, {2, 1, 20, 1});
        tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
        tell(match, MessageId::HEALTH_LOST, {3, 1, 30, 1});
        finish_simultaneous_shot_stats(match.state);
        CHECK(match.record(1, 1).damage_to_enemies == 50u);
        CHECK(match.record(1, 1).kills == 2u);
        return write_state(match.state);
    };
    CHECK(state_after(true) == state_after(false));
}

TEST_CASE("a side state's equality compares every field", "[simultaneous turns]") {
    const SimultaneousTeamTurn turn{};
    CHECK(turn == SimultaneousTeamTurn{});
    const auto team_differs = [&](auto change) {
        SimultaneousTeamTurn changed = turn;
        change(changed);
        CHECK_FALSE(turn == changed);
    };
    team_differs([](SimultaneousTeamTurn& value) { value.worm_turn_ended = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.shot_ended_turn = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.fired = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.retreat_expired = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.retreat_active = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.reserved_weapon = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.worm = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.shooter_worm = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.retreat_time_ms = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.retreat_time_total_ms = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.damage_dealt = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.kills = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.turn_damage_dealt[0] = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.turn_kills[0] = 1; });
    team_differs([](SimultaneousTeamTurn& value) { value.shots.push_back(SimultaneousShot{.worm = 1}); });
    team_differs([](SimultaneousTeamTurn& value) { value.shots.push_back(SimultaneousShot{.resolved = 1}); });
    team_differs([](SimultaneousTeamTurn& value) { value.shots.push_back(SimultaneousShot{.finalized = 1}); });
    team_differs([](SimultaneousTeamTurn& value) { value.shots.push_back(SimultaneousShot{.damage_dealt = 1}); });
    team_differs([](SimultaneousTeamTurn& value) { value.shots.push_back(SimultaneousShot{.kills = 1}); });

    const SimultaneousTurnState state{};
    CHECK(state == SimultaneousTurnState{});
    const auto state_differs = [&](auto change) {
        SimultaneousTurnState changed = state;
        change(changed);
        CHECK_FALSE(state == changed);
    };
    state_differs([](SimultaneousTurnState& value) { value.playing = 1; });
    state_differs([](SimultaneousTurnState& value) { value.choosing_worm = 1; });
    state_differs([](SimultaneousTurnState& value) { value.ending = 1; });
    state_differs([](SimultaneousTurnState& value) { value.expired = 1; });
    state_differs([](SimultaneousTurnState& value) { value.source_team = 1; });
    state_differs([](SimultaneousTurnState& value) { value.source_worm = 1; });
    state_differs([](SimultaneousTurnState& value) { value.source_shot = 1; });
    state_differs([](SimultaneousTurnState& value) { value.source_depth = 1; });
    state_differs([](SimultaneousTurnState& value) { value.attack_worm = 1; });
    state_differs([](SimultaneousTurnState& value) { value.attack_team = 1; });
    state_differs([](SimultaneousTurnState& value) { value.attack_environmental = 1; });
    state_differs([](SimultaneousTurnState& value) { value.source_environmental = 1; });
    state_differs([](SimultaneousTurnState& value) { value.crate_shower_team = 1; });
    state_differs([](SimultaneousTurnState& value) { value.window_start_frame = 1; });
    state_differs([](SimultaneousTurnState& value) { value.teams[0].fired = 1; });
    TestMatch match({1});
    CHECK_FALSE(match.state.simultaneous_turns.has_value());
    enable_simultaneous_turns(match.state);
    CHECK(match.state.simultaneous_turns.has_value());
    match.state.simultaneous_turns.value().playing = 1;
    enable_simultaneous_turns(match.state);
    CHECK(match.state.simultaneous_turns.value().playing == 0);
}

TEST_CASE("settling reads the physics, losing control and each team's pending weapon effects", "[simultaneous turns]") {
    TestMatch plain({1});
    CHECK(simultaneous_settled(plain.state));

    TestMatch match = simultaneous_match({1, 1});
    CHECK(simultaneous_settled(match.state));
    match.state.data.frame.physics_countdown = 1;
    CHECK_FALSE(simultaneous_settled(match.state));
    match.state.data.frame.physics_countdown = 0;
    match.state.transient.lose_control_timer = 1;
    CHECK_FALSE(simultaneous_settled(match.state));
    match.state.transient.lose_control_timer = 0;
    match.team(1).block.busy = 1;
    CHECK_FALSE(simultaneous_settled(match.state));
    match.team(1).block.busy = 0;
    match.team(2).block.walking_shots = 1;
    CHECK_FALSE(simultaneous_settled(match.state));
    match.team(2).block.walking_shots = 0;
    match.team(2).block.detonators_out = 1;
    CHECK_FALSE(simultaneous_settled(match.state));
    match.state.objects.remove(match.teams[1]);
    CHECK(simultaneous_settled(match.state));
}

TEST_CASE("ending or starting with no live team is harmless", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1});
    // Between turns the manager's turn end and the simultaneous helpers do nothing.
    end_window(match);
    CHECK_FALSE(match.state.simultaneous_turns.has_value());
    start_window(match);
    CHECK_FALSE((match.state.simultaneous_turns.has_value() && simultaneous_turn(match.state)));

    // A simultaneous team whose turn is already ended is not ended twice.
    start(match, 1);
    CHECK(simultaneous_plays(match.state, 1));
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_simultaneous_team(object, delivery, 0);
            end_simultaneous_team(object, delivery, 7);
            end_simultaneous_team(object, delivery, 1);
            end_simultaneous_team(object, delivery, 1);
        }
    });
    CHECK_FALSE(simultaneous_turn(match.state));
}

TEST_CASE("a round ending with the turn closes a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1});
    match.state.settings.round_ends_with_turn = true;
    start(match, 1);
    tell(match, MessageId::END_TURN, {1});
    CHECK(match.state.data.random.game_state == GameState::OVER);
}

TEST_CASE("ending a simultaneous team that is not playing does nothing", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    tell(match, MessageId::END_TURN, {2});
    end_team(match, 2);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK_FALSE(simultaneous_plays(match.state, 2));

    // The holder bounds are checked even if the manager's holder is not one of the six.
    TestMatch zero = simultaneous_match({1, 1});
    start(zero, 1);
    zero.manager().turn.team = 0;
    end_window(zero);
    CHECK_FALSE(simultaneous_turn(zero.state));

    TestMatch high = simultaneous_match({1});
    start(high, 1);
    high.manager().turn.team = 7;
    end_window(high);
    CHECK_FALSE(simultaneous_turn(high.state));
}

TEST_CASE("weapon used branches for simultaneous teams", "[simultaneous turns]") {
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
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 3000u);
    team_data(match, 2).active_worm = 9;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    team_data(match, 2).active_worm = 1;

    // The shot marks: already ended, retreating, shots matching the limit, shots keeping the turn.
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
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
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
}

TEST_CASE("a select worm weapon readying its team's choice in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SELECT_WORM);
    weapon.ends_turn = 0;
    weapon.starts_retreat = 0;
    start(match, 1);
    CHECK(match.state.simultaneous_turns.value().choosing_worm == 0);

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.simultaneous_turns.value().choosing_worm == 0x02u);
    CHECK(may_choose_worm(match.state, 2));
    match.state.simultaneous_turns.value().choosing_worm = 0;
    weapon.type = std::to_underlying(InPlaceType::FIRE_PUNCH);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.simultaneous_turns.value().choosing_worm == 0);
    weapon.aim_style = AimStyle::AIMED;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.simultaneous_turns.value().choosing_worm == 0);
}

TEST_CASE("weapon put away branches for simultaneous teams", "[simultaneous turns]") {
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
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);

    // A non-retreating weapon starts no retreat.
    weapon.starts_retreat = 0;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    weapon.starts_retreat = 1;
    // Shots keeping the turn leave it alone unless the worms are being placed.
    match.state.settings.shots_keep_turn = true;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    match.manager().turn.cursors.placing_worms = 1;
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 1);
    CHECK(match.manager().turn.timer_target == 0u);
    match.state.settings.shots_keep_turn = false;
    match.manager().turn.cursors.placing_worms = 0;

    // A repeated placed weapon keeps its time; a single placed or aimed one does not.
    match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms = 7000;
    weapon.aim_style = AimStyle::PLACED;
    weapon.type = std::to_underlying(PlacedType::SINGLE);
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 3000u);
    match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms = 7000;
    weapon.aim_style = AimStyle::AIMED;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 3000u);

    // A team's active worm missing from its record leaves the retreat without a worm state.
    match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms = 7000;
    team_data(match, 2).active_worm = 0;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 3000u);
    team_data(match, 2).active_worm = 9;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    team_data(match, 2).active_worm = 1;

    // A team not playing is passed on.
    tell(match, MessageId::END_TURN, {2});
    match.state.simultaneous_turns.value().teams[1].retreat_active = 0;
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
}

TEST_CASE("surrender and weapon choice bounds in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.data.teams.inventories[0].counts[5] = 3;
    match.state.data.teams.inventories[1].counts[5] = 3;
    start(match, 1);

    // The selection succeeds for the playing team with its ammunition and
    // choice open, then the same selection is refused once it has ended.
    match.team(2).block.weapon_choice_open = 1;
    match.team(2).block.weapon = Weapon::NONE;
    match.worm(2, 1).block.weapon = 0;
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(match.worm(2, 1).block.weapon == static_cast<std::uint32_t>(std::to_underlying(Weapon::SHEEP_LAUNCHER)));
    CHECK(match.state.data.teams.inventories[1].counts[5] == 3);
    match.team(2).block.weapon = Weapon::NONE;
    match.worm(2, 1).block.weapon = 0;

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

TEST_CASE("next worm branches in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({2, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    tell(match, MessageId::NEXT_WORM, {0});
    tell(match, MessageId::NEXT_WORM, {7});
    match.state.simultaneous_turns.value().choosing_worm = 0;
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

TEST_CASE("simultaneous window update branches", "[simultaneous turns]") {
    // A frozen or ending timer does not run.
    TestMatch frozen = simultaneous_match({1, 1});
    start(frozen, 1);
    frozen.manager().turn.timer_frozen = 1;
    frozen.manager().turn.turn_time_left_ms = 10000;
    update(frozen);
    CHECK(frozen.manager().turn.turn_time_left_ms == 10000);
    frozen.manager().turn.timer_frozen = 0;
    frozen.state.simultaneous_turns.value().ending = 1;
    update(frozen);
    CHECK(frozen.manager().turn.turn_time_left_ms == 10000);

    // A frozen timer holds off the time's end too.
    TestMatch frozen_end = simultaneous_match({1, 1});
    start(frozen_end, 1);
    frozen_end.manager().turn.turn_time_left_ms = 0;
    frozen_end.manager().turn.timer_frozen = 1;
    update(frozen_end);
    CHECK(simultaneous_turn(frozen_end.state));

    // A retreat without a length lasts a frame.
    TestMatch short_retreat = simultaneous_match({1, 1});
    start(short_retreat, 1);
    short_retreat.state.data.frame.physics_countdown = 1;
    short_retreat.state.simultaneous_turns.value().teams[1].retreat_active = 1;
    short_retreat.state.simultaneous_turns.value().teams[1].retreat_time_total_ms = 0;
    update(short_retreat);
    CHECK(short_retreat.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    CHECK(short_retreat.state.simultaneous_turns.value().teams[1].retreat_time_ms == 1u);

    // A retreat's end with the team object gone is noted and keeps the team playing.
    TestMatch gone = simultaneous_match({1, 1});
    start(gone, 1);
    gone.state.simultaneous_turns.value().teams[1].retreat_expired = 1;
    gone.state.objects.remove(gone.teams[1]);
    update(gone);
    CHECK(noted(gone.state, "a retreat's end without the team's object"));
    CHECK(simultaneous_plays(gone.state, 2));

    // With the holder's turn ended, the other team keeps playing.
    TestMatch holder_ended = simultaneous_match({1, 1});
    start(holder_ended, 1);
    tell(holder_ended, MessageId::END_TURN, {1});
    update(holder_ended);
    CHECK_FALSE(simultaneous_plays(holder_ended.state, 1));
    CHECK(simultaneous_plays(holder_ended.state, 2));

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
    shower.state.simultaneous_turns.value().teams[0].worm_turn_ended = 1;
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

TEST_CASE("time out branches in a simultaneous window", "[simultaneous turns]") {
    // Teams not playing, with no active worm, or dead are passed over properly.
    TestMatch match = simultaneous_match({1, 1, 1, 1});
    match.state.settings.retreat_on_timeout = true;
    match.state.data.teams.teams[3].eliminated = 1;
    start(match, 1);
    match.manager().turn.turn_time_left_ms = 0;
    match.record(2, 1).control_state = WormState::DEAD;
    team_data(match, 3).active_worm = 9;
    update(match);
    CHECK(match.state.simultaneous_turns.value().ending == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 1);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK_FALSE(simultaneous_plays(match.state, 3));
    CHECK_FALSE(simultaneous_plays(match.state, 4));

    // A flung worm gets the shorter retreat.
    TestMatch knocked = simultaneous_match({1});
    knocked.state.settings.retreat_on_timeout = true;
    start(knocked, 1);
    knocked.record(1, 1).control_state = WormState::KNOCKED;
    knocked.manager().turn.turn_time_left_ms = 0;
    update(knocked);
    CHECK(knocked.state.simultaneous_turns.value().teams[0].retreat_time_total_ms == 1000u);

    // The time's end reads every playing team's worm while looking for one still moving.
    for (const std::uint32_t active : {0u, 9u}) {
        TestMatch waiting = simultaneous_match({1, 1, 1});
        waiting.state.data.teams.teams[2].eliminated = 1;
        start(waiting, 1);
        team_data(waiting, 2).active_worm = active;
        waiting.manager().turn.turn_time_left_ms = 0;
        update(waiting);
        CHECK_FALSE(simultaneous_turn(waiting.state));
    }

    // One team still moving stops the search and holds the time's end off for the others.
    TestMatch running = simultaneous_match({1, 1, 1});
    start(running, 1);
    running.manager().turn.turn_time_left_ms = 0;
    running.record(1, 1).turn_running = 1;
    update(running);
    CHECK(simultaneous_turn(running.state));
    CHECK(running.team(1).block.has_turn == 1);
}

TEST_CASE("a simultaneous window's expired time refuses new actions while an action finishes", "[simultaneous turns]") {
    // With the choice open and ammunition, the same command switches two
    // healthy worms outside the expired window.
    TestMatch open = simultaneous_match({1, 2});
    open.state.settings.worm_select = WormSelect::CHOSEN;
    start(open, 1);
    open.state.simultaneous_turns.value().choosing_worm = 0x02;
    const auto open_worm = open.team(2).block.worm;
    tell(open, MessageId::NEXT_WORM, {2});
    CHECK(open.team(2).block.worm != open_worm);

    TestMatch match = simultaneous_match({1, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.state.setup.weapons[1].aim_style = AimStyle::AIMED;
    match.state.setup.weapons[1].options = std::to_underlying(FiringMode::GUNFIRE);
    match.state.setup.weapons[1].parameter = 1;
    match.state.setup.weapons[1].shot_limit = 1;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::SHEEP_LAUNCHER)] = 1;
    start(match, 1);
    const std::uint32_t active = team_data(match, 2).active_worm;
    REQUIRE(active >= 1);
    REQUIRE(active <= 8);
    match.team(2).block.weapon = Weapon::BAZOOKA;
    match.worm(2, active).block.weapon = 1;
    match.record(1, 1).turn_running = 1;
    match.manager().turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.state.simultaneous_turns.value().expired == 1);
    CHECK(match.state.simultaneous_turns.value().ending == 0);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));

    // Selecting a new worm is refused too, even with its choice still open
    // and two worms able to change the choice.
    const auto worm = match.team(2).block.worm;
    match.state.simultaneous_turns.value().choosing_worm = 0x02;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(match.team(2).block.worm == worm);

    // The second team's new shot, movement and settings are refused.
    tell(match, MessageId::FIRE, {2});
    CHECK(match.worm(2, active).block.shots == 0u);
    tell(match, MessageId::WALK_LEFT, {2});
    CHECK(match.worm(2, active).block.left_held == 0u);
    tell(match, MessageId::SET_FUSE, {2, static_cast<std::int32_t>(active), 3});
    tell(match, MessageId::SET_TARGET, {2, static_cast<std::int32_t>(active), 0, 0, 0});
    tell(match, MessageId::SELECT_WEAPON, {2, static_cast<std::int32_t>(active), 5, 0});
    CHECK(match.team(2).block.weapon == Weapon::BAZOOKA);

    // The running action's completion key is let through.
    tell(match, MessageId::FIRE_RELEASED, {1});
    match.record(1, 1).turn_running = 0;
    update(match);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("timeout keeps a retreat that had already started", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.settings.retreat_on_timeout = true;
    start(match, 1);
    SimultaneousTeamTurn& waiting = match.state.simultaneous_turns.value().teams[1];
    waiting.retreat_time_ms = 40;
    waiting.retreat_time_total_ms = 3000;
    match.record(1, 1).turn_running = 1;
    match.manager().turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.state.simultaneous_turns.value().expired == 1);
    CHECK(waiting.retreat_time_ms == 20u);
    CHECK(waiting.retreat_active == 0);
    CHECK(waiting.retreat_time_total_ms == 3000u);

    // Once the holder's action finishes, only the holder is granted the
    // timeout retreat; team 2 keeps its remaining 20 ms.
    match.record(1, 1).turn_running = 0;
    update(match);
    CHECK(match.state.simultaneous_turns.value().ending == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 1u);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_total_ms == 3000u);
    CHECK(waiting.retreat_active == 0);
    CHECK(waiting.retreat_time_ms == 20u);
    CHECK(waiting.retreat_time_total_ms == 3000u);

    // The holder's retreat starts at its full length, and team 2's runs out.
    update(match);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_ms == 3000u);
    CHECK(waiting.retreat_time_ms == 0u);
    CHECK(waiting.retreat_expired == 1u);
    CHECK(waiting.worm_turn_ended == 1u);

    // A pending retreat action or an expired retreat is preserved too.
    TestMatch active = simultaneous_match({1, 1});
    active.state.settings.retreat_on_timeout = true;
    start(active, 1);
    SimultaneousTeamTurn& active_turn = active.state.simultaneous_turns.value().teams[1];
    active_turn.retreat_active = 1;
    active_turn.retreat_time_total_ms = 700;
    active.manager().turn.turn_time_left_ms = 0;
    update(active);
    CHECK(active.state.simultaneous_turns.value().ending == 1);
    CHECK(active_turn.retreat_active == 1);
    CHECK(active_turn.retreat_time_total_ms == 700u);

    TestMatch expired = simultaneous_match({1, 1});
    expired.state.settings.retreat_on_timeout = true;
    start(expired, 1);
    SimultaneousTeamTurn& expired_turn = expired.state.simultaneous_turns.value().teams[1];
    expired_turn.retreat_expired = 1;
    expired_turn.worm_turn_ended = 1;
    expired.manager().turn.turn_time_left_ms = 0;
    update(expired);
    CHECK(expired.state.simultaneous_turns.value().ending == 1);
    CHECK(expired_turn.retreat_expired == 1);
    CHECK(expired_turn.worm_turn_ended == 1);

    // A team whose worm is already done is ended rather than given a retreat.
    TestMatch done = simultaneous_match({1, 1});
    done.state.settings.retreat_on_timeout = true;
    start(done, 1);
    done.state.simultaneous_turns.value().teams[1].worm_turn_ended = 1;
    done.manager().turn.turn_time_left_ms = 0;
    update(done);
    CHECK(done.state.simultaneous_turns.value().ending == 1);
    CHECK_FALSE(simultaneous_plays(done.state, 2));
    CHECK(done.team(2).block.has_turn == 0);
}

TEST_CASE("a timeout without retreats keeps an existing retreat and ends the others", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.settings.retreat_on_timeout = false;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 1;
    match.state.setup.weapons[1].retreat_time = 3000;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    SimultaneousTeamTurn& waiting = match.state.simultaneous_turns.value().teams[1];
    CHECK(waiting.retreat_active == 1);
    CHECK(waiting.retreat_time_total_ms == 3000u);

    // Team 2 is still retreating, with 40 ms left, when the clock runs out.
    waiting.retreat_active = 0;
    waiting.retreat_time_ms = 40;
    match.manager().turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.state.simultaneous_turns.value().ending == 1);
    CHECK_FALSE(simultaneous_plays(match.state, 1));
    CHECK(match.team(1).block.has_turn == 0);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 0);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_time_ms == 0);
    CHECK(simultaneous_plays(match.state, 2));
    CHECK(match.team(2).block.has_turn == 1);
    CHECK(waiting.retreat_active == 0);
    CHECK(waiting.retreat_time_ms == 40u);
    CHECK(waiting.retreat_expired == 0);
    CHECK(waiting.retreat_time_total_ms == 3000u);

    // The preserved retreat runs out and closes the window.
    update(match);
    CHECK(waiting.retreat_time_ms == 20u);
    CHECK(simultaneous_plays(match.state, 2));
    update(match);
    CHECK(waiting.retreat_time_ms == 0u);
    CHECK(waiting.retreat_expired == 1u);
    CHECK(waiting.worm_turn_ended == 1u);
    update(match);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.team(2).block.has_turn == 0);
}

TEST_CASE("a simultaneous window resets every team's flags and uses a non-holder's utilities", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.setup.weapons[weapon_index(Weapon::DAMAGEX2)].parameter = 4;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::DAMAGEX2)] = 1;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::DOUBLE_TIME)] = 1;
    for (std::uint32_t team = 1; team <= 3; ++team) {
        team_data(match, team).flags = 0x17;
    }

    start(match, 1);
    CHECK(team_data(match, 1).flags == 0u);
    CHECK(team_data(match, 2).flags == 0u);
    CHECK(team_data(match, 3).flags == 0u);
    match.state.simultaneous_turns.value().teams[1].retreat_time_ms = 1000;
    update(match);
    CHECK(team_data(match, 2).flags == 0x10u);
    CHECK(team_data(match, 1).flags == 0u);
    CHECK(team_data(match, 3).flags == 0u);
    CHECK(match.state.data.teams.inventories[1].counts[weapon_index(Weapon::DAMAGEX2)] == 0);
    CHECK(match.state.data.teams.inventories[1].counts[weapon_index(Weapon::DOUBLE_TIME)] == 0);
    CHECK(match.state.data.frame.movement_speed == 2u);
    CHECK(match.state.data.frame.gravity_percent == 100);
    CHECK(match.manager().turn.turn_time_doublings == 1u);
    CHECK(match.manager().turn.turn_time_left_ms == 59960);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_ms == 1980u);

    // A second window clears the flags of the teams that are still playing.
    team_data(match, 2).flags = 0x17;
    team_data(match, 3).flags = 0x17;
    for (SimultaneousTeamTurn& turn_state : match.state.simultaneous_turns.value().teams) {
        turn_state.shot_ended_turn = 1;
    }

    tell(match, MessageId::END_TURN, {1});
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::END_TURN, {3});
    CHECK_FALSE(simultaneous_turn(match.state));
    match.state.transient.lines.head = 0;
    match.state.transient.lines.tail = 0;
    match.state.transient.lines.state = LineState::NONE;
    match.state.transient.lines.hold_ms = 0;
    match.state.data.frame.physics_countdown = 0;
    match.state.transient.lose_control_timer = 0;
    update(match);
    CHECK(simultaneous_turn(match.state));
    CHECK(team_data(match, 1).flags == 0u);
    CHECK(team_data(match, 2).flags == 0u);
    CHECK(team_data(match, 3).flags == 0u);
}

TEST_CASE("a non-holder team's shot damages and kills another team's worm", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.data.teams.inventories[1].counts[1] = 1;
    start(match, 1);
    match.record(3, 1).health = 80;
    match.record(3, 1).starting_health = 100;
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.simultaneous_turns.value().source_team == 2);
    CHECK(match.state.simultaneous_turns.value().source_worm == 1);

    // A direct health loss is attributed to team 2's worm, not the holder's.
    tell(match, MessageId::HEALTH_LOST, {3, 1, 20, 1});
    CHECK(match.record(3, 1).damage_received == 20u);
    CHECK(match.record(2, 1).damage_to_enemies == 20u);
    CHECK(match.record(1, 1).damage_to_enemies == 0u);
    CHECK(match.record(3, 1).killer_team == 2u);
    CHECK(match.record(3, 1).killer_slot == 1u);
    CHECK(match.state.simultaneous_turns.value().teams[1].damage_dealt == 20u);
    CHECK(match.state.simultaneous_turns.value().teams[1].kills == 0u);

    // A team 2 push kills team 3's worm; team 1 and team 2 ignore its strike.
    match.record(1, 1).control_state = WormState::KAMIKAZE;
    match.record(2, 1).control_state = WormState::KAMIKAZE;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    match.worm(2, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 100, 2});
    CHECK(match.record(3, 1).health == 0);
    CHECK(match.record(3, 1).damage_received == 100u);
    CHECK(match.record(2, 1).damage_to_enemies == 100u);
    CHECK(match.record(1, 1).damage_to_enemies == 0u);
    CHECK(match.record(2, 1).kills == 1u);
    CHECK(match.record(2, 1).queued_reactions == 1u);
    CHECK(match.record(1, 1).kills == 0u);
    CHECK(match.record(3, 1).killer_team == 2u);
    CHECK(match.state.simultaneous_turns.value().teams[1].damage_dealt == 100u);
    CHECK(match.state.simultaneous_turns.value().teams[1].kills == 1u);
    CHECK(match.state.data.teams.turn_kills == 1u);
    CHECK(match.state.data.teams.teams[0].previous_alliance_group == 100);

    // A push or explosion from nobody leaves the previous shot's source after it.
    match.record(3, 1).control_state = WormState::KAMIKAZE;
    match.worm(3, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 0, 0});
    CHECK(match.state.simultaneous_turns.value().source_team == 2);
    tell(match, MessageId::EXPLOSION, {0, 0, 0, 0, 0, 0, 2});
    CHECK(match.state.simultaneous_turns.value().source_team == 2);

    // Team 2's next shot missed: its shot statistics count it once.
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 0);
    CHECK(match.record(2, 1).shots_fired == 1u);
    CHECK(match.record(2, 1).shots_missed == 0u);
    CHECK(match.record(2, 1).most_kills_in_a_turn == 1);
    CHECK(match.record(2, 1).most_damage_in_a_turn == 100);
    CHECK(match.record(1, 1).shots_fired == 0u);
}

TEST_CASE("a simultaneous game's shot statistics count misses and keep records that stand", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.data.teams.inventories[0].counts[1] = 2;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, 1).shots_fired == 1u);
    CHECK(match.record(2, 1).shots_missed == 1u);
    CHECK(match.record(2, 1).most_kills_in_a_turn == 0);
    CHECK(match.record(2, 1).most_damage_in_a_turn == 0);

    // Lower than the worm's records: only the shot counts.
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    team_turn.fired = 1;
    team_turn.shooter_worm = 1;
    team_turn.damage_dealt = 10;
    team_turn.kills = 1;
    match.record(2, 1).most_kills_in_a_turn = 5;
    match.record(2, 1).most_damage_in_a_turn = 50;
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, 1).shots_fired == 2u);
    CHECK(match.record(2, 1).shots_missed == 1u);
    CHECK(match.record(2, 1).most_kills_in_a_turn == 5);
    CHECK(match.record(2, 1).most_damage_in_a_turn == 50);

    // A fired mark without a valid worm is cleared without touching a record.
    for (const std::uint8_t invalid : {std::uint8_t{0}, std::uint8_t{9}}) {
        team_turn.fired = 1;
        team_turn.shooter_worm = invalid;
        finish_simultaneous_shot_stats(match.state);
        CHECK(team_turn.fired == 0);
    }
    CHECK(match.record(2, 1).shots_fired == 2u);

    // With no active window state, the helper does nothing.
    TestMatch no_state = simultaneous_match({1});
    finish_simultaneous_shot_stats(no_state.state);
    finish_simultaneous_team_shot(no_state.state, 1);
    CHECK(simultaneous_shot_available(no_state.state, 1, Weapon::BAZOOKA));
    CHECK_FALSE(take_simultaneous_ammo(no_state.state, 1));
    CHECK_FALSE(no_state.state.simultaneous_turns.has_value());

    // Teams past the six and inactive rules are ignored too.
    finish_simultaneous_team_shot(match.state, 0);
    finish_simultaneous_team_shot(match.state, 7);
    TestMatch inactive({1});
    finish_simultaneous_team_shot(inactive.state, 1);
}

TEST_CASE("simultaneous shot helpers cover bounds and direct paths", "[simultaneous turns]") {
    TestMatch plain({1});
    add_simultaneous_team_shot(plain.state, 1, 1);
    CHECK(begin_simultaneous_attack(plain.state, 1) == 0u);
    CHECK_FALSE(add_simultaneous_shot_damage(plain.state, 1, 1, 10, false));
    CHECK_FALSE(finish_simultaneous_attack(plain.state, 1, 0));
    restore_simultaneous_source(plain.state, 0, 0, 0, 0);

    TestMatch no_state = simultaneous_match({1});
    add_simultaneous_team_shot(no_state.state, 1, 1);
    CHECK(begin_simultaneous_attack(no_state.state, 1) == 0u);
    CHECK_FALSE(add_simultaneous_shot_damage(no_state.state, 1, 1, 10, false));
    CHECK_FALSE(finish_simultaneous_attack(no_state.state, 1, 0));
    restore_simultaneous_source(no_state.state, 0, 0, 0, 0);

    TestMatch bounds = simultaneous_match({1});
    start(bounds, 1);
    add_simultaneous_team_shot(bounds.state, 0, 1);
    add_simultaneous_team_shot(bounds.state, 7, 1);
    CHECK(begin_simultaneous_attack(bounds.state, 0) == 0u);
    CHECK(begin_simultaneous_attack(bounds.state, 7) == 0u);
    CHECK_FALSE(add_simultaneous_shot_damage(bounds.state, 0, 1, 10, false));
    CHECK_FALSE(add_simultaneous_shot_damage(bounds.state, 7, 1, 10, false));
    CHECK_FALSE(finish_simultaneous_attack(bounds.state, 0, 0));
    CHECK_FALSE(finish_simultaneous_attack(bounds.state, 7, 0));

    TestMatch match = simultaneous_match({2, 2});
    start(match, 1);
    SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    SimultaneousTeamTurn& team_turn = state.teams[1];
    team_turn.shooter_worm = 2;
    CHECK(begin_simultaneous_attack(match.state, 2) == 0u);
    CHECK(state.source_worm == 2u);
    CHECK(state.source_depth == 1u);
    restore_simultaneous_source(match.state, 0, 0, 0, 0);

    state.source_team = 2;
    finish_simultaneous_team_shot(match.state, 2);
    CHECK(state.source_shot == 0u);
    restore_simultaneous_source(match.state, 2, 2, 0, 0);
    CHECK(team_turn.fired == 0);

    add_simultaneous_team_shot(match.state, 2, 1);
    add_simultaneous_team_shot(match.state, 2, 1);
    CHECK(team_turn.shots.size() == 2u);
    CHECK(state.source_shot == 1u);
    CHECK_FALSE(add_simultaneous_shot_damage(match.state, 1, 1, 10, false));
    state.source_shot = 0;
    CHECK_FALSE(add_simultaneous_shot_damage(match.state, 2, 1, 10, false));
    state.source_shot = 99;
    CHECK_FALSE(add_simultaneous_shot_damage(match.state, 2, 1, 10, false));
    state.source_shot = 1;
    CHECK_FALSE(add_simultaneous_shot_damage(match.state, 2, 2, 10, false));
    CHECK(add_simultaneous_shot_damage(match.state, 2, 1, 10, false));
    CHECK(state.source_shot == 2u);
    CHECK(team_turn.shots[0].resolved == 1u);
    CHECK(add_simultaneous_shot_damage(match.state, 2, 1, 20, true));
    CHECK(team_turn.shots[1].kills == 1u);
    team_turn.shots[1].finalized = 1;
    CHECK_FALSE(add_simultaneous_shot_damage(match.state, 2, 1, 5, false));
    restore_simultaneous_source(match.state, 7, 1, 0, 0);
    restore_simultaneous_source(match.state, 2, 1, 99, 0);
    restore_simultaneous_source(match.state, 2, 1, 0, 0);
    CHECK(team_turn.fired == 1u);

    TestMatch attack = simultaneous_match({2});
    start(attack, 1);
    add_simultaneous_team_shot(attack.state, 1, 1);
    add_simultaneous_team_shot(attack.state, 1, 1);
    CHECK_FALSE(finish_simultaneous_attack(attack.state, 1, 0));
    CHECK_FALSE(finish_simultaneous_attack(attack.state, 1, 99));
    CHECK(finish_simultaneous_attack(attack.state, 1, 1));
    CHECK_FALSE(finish_simultaneous_attack(attack.state, 1, 2));

    TestMatch ready = simultaneous_match({2});
    start(ready, 1);
    add_simultaneous_team_shot(ready.state, 1, 1);
    SimultaneousTurnState& ready_state = ready.state.simultaneous_turns.value();
    SimultaneousTeamTurn& ready_turn = ready_state.teams[0];
    ready_turn.shots[0].resolved = 1;
    ready_turn.shots[0].damage_dealt = 5;
    ready_turn.shots.push_back(SimultaneousShot{.worm = 1});
    ready_state.source_team = 1;
    ready_state.source_shot = 1;
    finish_simultaneous_team_shot(ready.state, 1);
    CHECK(ready_state.source_shot == 2u);
    CHECK(ready.state.data.teams.teams[0].worms[0].shots_fired == 1u);

    TestMatch sync_source = simultaneous_match({2});
    start(sync_source, 1);
    add_simultaneous_team_shot(sync_source.state, 1, 1);
    SimultaneousTurnState& sync_state = sync_source.state.simultaneous_turns.value();
    SimultaneousTeamTurn& sync_turn = sync_state.teams[0];
    sync_turn.shots[0].resolved = 1;
    sync_turn.shots[0].damage_dealt = 5;
    sync_turn.shots.push_back(SimultaneousShot{.worm = 1});
    sync_state.source_team = 1;
    sync_state.source_shot = 2;
    finish_simultaneous_team_shot(sync_source.state, 1);
    CHECK(sync_state.source_shot == 2u);
    CHECK(sync_turn.shooter_worm == 1u);

    TestMatch foreign = simultaneous_match({1, 1});
    start(foreign, 1);
    SimultaneousTurnState& foreign_state = foreign.state.simultaneous_turns.value();
    SimultaneousTeamTurn& foreign_turn = foreign_state.teams[1];
    foreign_turn.shots.push_back(SimultaneousShot{.worm = 1, .resolved = 1, .damage_dealt = 5});
    foreign_turn.shots.push_back(SimultaneousShot{.worm = 1});
    foreign_state.source_team = 1;
    finish_simultaneous_team_shot(foreign.state, 2);
    CHECK(foreign_turn.fired == 1u);

    TestMatch mixed = simultaneous_match({2});
    start(mixed, 1);
    SimultaneousTurnState& mixed_state = mixed.state.simultaneous_turns.value();
    SimultaneousTeamTurn& mixed_turn = mixed_state.teams[0];
    mixed_turn.shots.push_back(SimultaneousShot{.worm = 1, .finalized = 1});
    mixed_turn.shots.push_back(SimultaneousShot{.worm = 1, .damage_dealt = 5});
    mixed_turn.shots.push_back(SimultaneousShot{.worm = 1, .kills = 1});
    mixed_turn.shots.push_back(SimultaneousShot{.worm = 1});
    mixed_state.source_team = 1;
    mixed_state.source_shot = 0;
    finish_simultaneous_team_shot(mixed.state, 1);
    CHECK(mixed_state.source_shot == 4u);
    CHECK(mixed_turn.fired == 1u);

    TestMatch overshot = simultaneous_match({2});
    start(overshot, 1);
    SimultaneousTurnState& overshot_state = overshot.state.simultaneous_turns.value();
    SimultaneousTeamTurn& overshot_turn = overshot_state.teams[0];
    overshot_turn.shots.push_back(SimultaneousShot{.worm = 1, .resolved = 1, .damage_dealt = 5});
    overshot_turn.shots.push_back(SimultaneousShot{.worm = 1});
    overshot_state.source_team = 1;
    overshot_state.source_shot = 99;
    finish_simultaneous_team_shot(overshot.state, 1);
    CHECK(overshot_state.source_shot == 2u);

    TestMatch cleared = simultaneous_match({1, 1});
    start(cleared, 1);
    SimultaneousTurnState& cleared_state = cleared.state.simultaneous_turns.value();
    cleared_state.teams[1].shots.push_back(SimultaneousShot{.worm = 1, .resolved = 1, .damage_dealt = 5});
    cleared_state.source_team = 1;
    finish_simultaneous_team_shot(cleared.state, 2);
    CHECK(cleared_state.source_shot == 0u);

    TestMatch sync_final = simultaneous_match({1});
    start(sync_final, 1);
    SimultaneousTurnState& sync_final_state = sync_final.state.simultaneous_turns.value();
    SimultaneousTeamTurn& sync_final_turn = sync_final_state.teams[0];
    add_simultaneous_team_shot(sync_final.state, 1, 1);
    sync_final_turn.shots[0].finalized = 1;
    restore_simultaneous_source(sync_final.state, 1, 1, 1, 0);
    CHECK(sync_final_turn.fired == 0u);

    TestMatch legacy = simultaneous_match({2});
    start(legacy, 1);
    SimultaneousTeamTurn& legacy_turn = legacy.state.simultaneous_turns.value().teams[0];
    legacy_turn.fired = 1;
    legacy_turn.shooter_worm = 1;
    legacy_turn.damage_dealt = 10;
    legacy_turn.kills = 1;
    finish_simultaneous_team_shot(legacy.state, 1);
    CHECK(legacy_turn.fired == 0u);
    CHECK(legacy.state.data.teams.teams[0].worms[0].shots_fired == 1u);

    TestMatch block = simultaneous_match({1});
    start(block, 1);
    block.state.simultaneous_turns.value().teams[0].retreat_time_ms = 3000;
    for (const MessageId id : {MessageId::FIRE, MessageId::FIRE_RELEASED, MessageId::SET_FUSE, MessageId::SET_COUNT,
                               MessageId::SET_BOUNCE, MessageId::SET_TARGET}) {
        CHECK(simultaneous_blocks_action(block.state, 1, id));
    }
    CHECK_FALSE(simultaneous_blocks_action(block.state, 1, MessageId::WALK_LEFT));
}

TEST_CASE("simultaneous damage outside a shot keeps the legacy totals", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    state.source_team = 1;
    state.source_worm = 1;
    state.source_shot = 0;
    match.record(2, 1).health = 0;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 10, 1});
    SimultaneousTeamTurn& team_turn = state.teams[0];
    CHECK(team_turn.damage_dealt == 10u);
    CHECK(team_turn.kills == 1u);
    match.record(2, 1).health = 5;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 5, 1});
    CHECK(team_turn.damage_dealt == 15u);
    CHECK(team_turn.kills == 1u);
}

TEST_CASE("a simultaneous game without active side state falls back to WA's turn damage", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.last_team = 1;
    turn.last_worm = 1;
    match.record(2, 1).health = 80;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 20, 1});
    CHECK(match.record(1, 1).damage_to_enemies == 20u);
    CHECK(match.record(2, 1).damage_received == 20u);
    match.record(1, 1).control_state = WormState::KAMIKAZE;
    match.record(2, 1).control_state = WormState::KAMIKAZE;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    match.worm(2, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 0, 0});
    tell(match, MessageId::EXPLOSION, {0, 0, 0, 0, 0, 0, 0});
    finish_simultaneous_shot_stats(match.state);
    CHECK_FALSE(match.state.simultaneous_turns.has_value());

    // An attack message from a team past the six falls back to nobody.
    TestMatch empty = simultaneous_match({});
    enable_simultaneous_turns(empty.state);
    tell(empty, MessageId::EXPLOSION, {0, 0, 0, 0, 0, 0, 7});
    CHECK(empty.state.simultaneous_turns.has_value());
}

TEST_CASE("a simultaneous window's expired action gate covers its states", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
    match.state.simultaneous_turns = SimultaneousTurnState{.playing = 0x03};
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
    match.state.simultaneous_turns.value().expired = 1;
    CHECK(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
    CHECK_FALSE(simultaneous_blocks_action(match.state, 0, MessageId::FIRE));
    CHECK_FALSE(simultaneous_blocks_action(match.state, 7, MessageId::FIRE));
    team_data(match, 2).active_worm = 1;
    CHECK(simultaneous_blocks_action(match.state, 2, MessageId::WALK_LEFT));
    CHECK(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
    match.record(2, 1).turn_running = 1;
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::FIRE_RELEASED));
    CHECK(simultaneous_blocks_action(match.state, 2, MessageId::WALK_LEFT));
    team_data(match, 2).active_worm = 9;
    CHECK(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
    team_data(match, 2).active_worm = 1;
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    team_turn.retreat_active = 1;
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::WALK_LEFT));
    team_turn.retreat_active = 0;
    team_turn.retreat_time_ms = 20;
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::WALK_LEFT));
    team_turn.retreat_time_ms = 0;
    team_turn.retreat_expired = 1;
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::WALK_LEFT));
    team_turn.retreat_expired = 0;
    match.state.simultaneous_turns.value().playing = 0;
    CHECK_FALSE(simultaneous_blocks_action(match.state, 2, MessageId::FIRE));
}

TEST_CASE("a shared alliance's last shot is reserved once and an unlimited count stays", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.set_alliance(2, 0);
    match.state.data.teams.inventories[0].counts[1] = 1;
    start(match, 1);
    tell(match, MessageId::SELECT_WEAPON, {1, 1, 1, 0});
    tell(match, MessageId::SELECT_WEAPON, {2, 1, 1, 0});
    CHECK(match.team(1).block.weapon == Weapon::BAZOOKA);
    CHECK(match.team(2).block.weapon == Weapon::BAZOOKA);
    CHECK(match.state.data.teams.inventories[0].counts[1] == 1);
    CHECK(simultaneous_shot_available(match.state, 1, Weapon::BAZOOKA));
    CHECK(simultaneous_shot_available(match.state, 2, Weapon::BAZOOKA));

    // The first shot reserves the last ammo; the second team's shot is refused.
    tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.state.data.teams.inventories[0].counts[1] == 0);
    CHECK(match.team(1).block.ammo_owed == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].reserved_weapon == 1);
    CHECK(simultaneous_shot_available(match.state, 1, Weapon::BAZOOKA));
    CHECK_FALSE(simultaneous_shot_available(match.state, 2, Weapon::BAZOOKA));
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.team(2).block.ammo_owed == 0);
    CHECK(match.state.simultaneous_turns.value().teams[1].shot_ended_turn == 0);
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 0);
    CHECK(match.state.data.teams.inventories[0].counts[1] == 0);

    // Its FIRE key and launch are refused while the last ammo is gone.
    match.state.setup.weapons[1].aim_style = AimStyle::AIMED;
    match.state.setup.weapons[1].options = std::to_underlying(FiringMode::GUNFIRE);
    match.state.setup.weapons[1].parameter = 1;
    match.state.setup.weapons[1].shot_limit = 1;
    match.worm(2, 1).block.weapon = 1;
    tell(match, MessageId::FIRE, {2});
    CHECK(match.worm(2, 1).block.shots == 0u);
    CHECK(match.worm(2, 1).entity.block.state == std::to_underlying(WormState::IDLE));
    match.call(match.worm_id(2, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            fire_from(object, LaunchAim{}, delivery);
        }
    });
    CHECK(match.worm(2, 1).entity.block.state == std::to_underlying(WormState::IDLE));

    // Putting the weapon away consumes the reservation without a second take.
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(match.team(1).block.ammo_owed == 0);
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    CHECK(match.state.simultaneous_turns.value().teams[0].reserved_weapon == 0);
    CHECK(match.state.data.teams.inventories[0].counts[1] == 0);

    // A selection after the last ammo is gone is refused.
    TestMatch selected = simultaneous_match({1, 1});
    selected.set_alliance(2, 0);
    selected.state.data.teams.inventories[0].counts[1] = 1;
    start(selected, 1);
    tell(selected, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    CHECK(selected.state.data.teams.inventories[0].counts[1] == 0);
    tell(selected, MessageId::SELECT_WEAPON, {2, 1, 1, 0});
    CHECK(selected.team(2).block.weapon == Weapon::NONE);

    // Unlimited ammo is not decremented and the reservation is cleared.
    TestMatch unlimited = simultaneous_match({1, 1});
    unlimited.state.data.teams.inventories[0].counts[1] = -1;
    start(unlimited, 1);
    tell(unlimited, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    CHECK(unlimited.state.data.teams.inventories[0].counts[1] == -1);
    CHECK(unlimited.state.simultaneous_turns.value().teams[0].reserved_weapon == 1);
    tell(unlimited, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    CHECK(unlimited.state.data.teams.inventories[0].counts[1] == -1);
    tell(unlimited, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(unlimited.state.simultaneous_turns.value().teams[0].reserved_weapon == 0);
    CHECK(unlimited.state.data.teams.inventories[0].counts[1] == -1);

    // The helpers themselves: same reservation, no ammo, and none held.
    unlimited.state.simultaneous_turns.value().teams[0].reserved_weapon = 1;
    CHECK(take_simultaneous_ammo(unlimited.state, 1));
    CHECK_FALSE(take_simultaneous_ammo(unlimited.state, 1));
    unlimited.state.data.teams.inventories[0].counts[1] = 1;
    CHECK(reserve_simultaneous_ammo(unlimited.state, 1, Weapon::BAZOOKA));
    CHECK(reserve_simultaneous_ammo(unlimited.state, 1, Weapon::BAZOOKA));
    unlimited.state.data.teams.inventories[0].counts[1] = 0;
    CHECK_FALSE(reserve_simultaneous_ammo(unlimited.state, 1, Weapon::GRENADE));
}

TEST_CASE("a shot keeps its shooter through worm selection", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 2, 1});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.state.settings.shots_keep_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    start(match, 1);
    const std::uint32_t first = team_data(match, 2).active_worm;
    REQUIRE(first >= 1);
    REQUIRE(first <= 2);
    const std::uint32_t other = first == 1 ? 2u : 1u;
    CHECK(match.state.simultaneous_turns.value().teams[1].worm == first);
    CHECK(match.state.simultaneous_turns.value().teams[1].shooter_worm == first);

    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(first), 0, 1, 1, 0, 0, 1});
    CHECK(match.state.simultaneous_turns.value().source_team == 2);
    CHECK(match.state.simultaneous_turns.value().source_worm == first);
    CHECK(match.state.simultaneous_turns.value().teams[1].shooter_worm == first);

    // Selecting the other worm updates only the current selection.
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(team_data(match, 2).active_worm == other);
    CHECK(match.state.simultaneous_turns.value().teams[1].worm == other);
    CHECK(match.state.simultaneous_turns.value().teams[1].shooter_worm == first);
    CHECK(match.state.simultaneous_turns.value().source_worm == first);

    // Direct and attack-message damage still credit the original shooter.
    tell(match, MessageId::HEALTH_LOST, {3, 1, 10, 1});
    CHECK(match.record(2, first).damage_to_enemies == 10u);
    CHECK(match.record(2, other).damage_to_enemies == 0u);
    CHECK(match.record(3, 1).killer_team == 2u);
    CHECK(match.record(3, 1).killer_slot == first);

    match.record(1, 1).control_state = WormState::KAMIKAZE;
    match.record(2, 1).control_state = WormState::KAMIKAZE;
    match.record(2, 2).control_state = WormState::KAMIKAZE;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    match.worm(2, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    match.worm(2, 2).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 20, 2});
    CHECK(match.record(2, first).damage_to_enemies == 30u);
    CHECK(match.record(2, other).damage_to_enemies == 0u);
    CHECK(match.record(3, 1).damage_received == 30u);
    CHECK(match.record(3, 1).killer_slot == first);

    // A non-turn-ending use by the newly selected worm leaves the shot's
    // ownership on the original shooter.
    match.state.setup.weapons[2].ends_turn = 0;
    match.state.setup.weapons[2].starts_retreat = 0;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::HOMING_MISSILE)] = 1;
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(other), 0, 1, 1, 0, 0, 2});
    CHECK(match.state.simultaneous_turns.value().source_team == 2);
    CHECK(match.state.simultaneous_turns.value().source_worm == first);
    CHECK(match.state.simultaneous_turns.value().teams[1].shooter_worm == first);
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 1);

    // Later damage from that shot still credits the original shooter.
    tell(match, MessageId::HEALTH_LOST, {1, 1, 5, 1});
    CHECK(match.record(2, first).damage_to_enemies == 35u);
    CHECK(match.record(2, other).damage_to_enemies == 0u);

    // The newly selected worm's own shot finalizes the preceding shot before
    // taking ownership.
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(other), 0, 1, 1, 0, 0, 1});
    CHECK(match.record(2, first).shots_fired == 1u);
    CHECK(match.record(2, first).most_damage_in_a_turn == 35);
    CHECK(match.record(2, other).shots_fired == 0u);
    CHECK(match.state.simultaneous_turns.value().source_worm == other);
    CHECK(match.state.simultaneous_turns.value().teams[1].shooter_worm == other);
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].damage_dealt == 0u);
    CHECK(match.state.simultaneous_turns.value().teams[1].kills == 0u);

    // The new shot's own damage and statistics are on the newly selected worm.
    tell(match, MessageId::HEALTH_LOST, {1, 1, 10, 1});
    CHECK(match.record(2, first).damage_to_enemies == 35u);
    CHECK(match.record(2, other).damage_to_enemies == 10u);
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, first).shots_fired == 1u);
    CHECK(match.record(2, other).shots_fired == 1u);
    CHECK(match.record(2, first).most_damage_in_a_turn == 35);
    CHECK(match.record(2, other).most_damage_in_a_turn == 10);
    CHECK(match.record(2, other).shots_missed == 0u);
}

TEST_CASE("a zero-health retreating worm resolves pending damage without control", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.settings.hurt_keeps_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 1;
    match.state.setup.weapons[1].retreat_time = 3000;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    CHECK(team_turn.retreat_active == 1);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    match.record(2, 1).health = 0;
    match.record(2, 1).pending_damage = 10;
    match.state.data.frame.physics_countdown = 0;
    update(match);

    CHECK(match.record(2, 1).pending_damage == 0u);
    CHECK(team_turn.retreat_active == 0);
    CHECK(team_turn.retreat_time_ms == 3000u);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    tell(match, MessageId::WALK_LEFT, {2});
    CHECK(match.worm(2, 1).block.left_held == 0u);
}

TEST_CASE("overlapping simultaneous shots keep their shooters until they resolve", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 2, 1, 1});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.state.settings.shots_keep_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::BAZOOKA)] = 3;
    start(match, 1);
    const std::uint32_t first = team_data(match, 2).active_worm;
    REQUIRE(first >= 1);
    REQUIRE(first <= 2);
    const std::uint32_t other = first == 1 ? 2u : 1u;
    const auto set_worm_state = [&](std::uint32_t team, std::uint32_t slot, WormState state) {
        match.record(team, slot).control_state = state;
        match.worm(team, slot).entity.block.state = std::to_underlying(state);
    };
    match.record(3, 1).health = 20;

    // Two shooters fire before either projectile resolves, and the second worm
    // fires once more before resolution.
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(first), 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(team_data(match, 2).active_worm == other);
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(other), 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(other), 0, 1, 1, 0, 0, 1});
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    CHECK(team_turn.shots.size() == 3u);
    CHECK(team_turn.shooter_worm == first);
    CHECK(match.state.simultaneous_turns.value().source_worm == first);
    CHECK(match.record(2, first).shots_fired == 0u);
    CHECK(match.record(2, other).shots_fired == 0u);

    // The untouched worms come out of the way of the pushes.
    set_worm_state(1, 1, WormState::KAMIKAZE);
    set_worm_state(2, 1, WormState::KAMIKAZE);
    set_worm_state(2, 2, WormState::KAMIKAZE);
    set_worm_state(4, 1, WormState::KAMIKAZE);

    // The first projectile resolves: it damages and kills for the first worm.
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 20, 2});
    CHECK(match.record(3, 1).health == 0);
    CHECK(match.record(2, first).damage_to_enemies == 20u);
    CHECK(match.record(2, first).damage_to_allies == 0u);
    CHECK(match.record(1, 1).damage_received == 0u);
    CHECK(match.record(2, 1).damage_received == 0u);
    CHECK(match.record(2, 2).damage_received == 0u);
    CHECK(match.record(3, 1).damage_received == 20u);
    CHECK(match.record(4, 1).damage_received == 0u);
    CHECK(match.record(2, first).kills == 1u);
    CHECK(match.record(2, other).damage_to_enemies == 0u);
    CHECK(match.record(2, other).kills == 0u);
    CHECK(team_turn.shooter_worm == other);
    CHECK(match.state.simultaneous_turns.value().source_worm == other);
    CHECK(team_turn.shots[0].damage_dealt == 20u);
    CHECK(team_turn.shots[1].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 1u);
    CHECK(team_turn.shots[1].resolved == 0u);

    // The second projectile resolves: it damages and kills for the selected
    // worm; the third shot stays outstanding and becomes its miss.
    set_worm_state(3, 1, WormState::KAMIKAZE);
    set_worm_state(4, 1, WormState::IDLE);
    match.worm(3, 1).block.struck_this_frame = 0;
    match.worm(4, 1).block.struck_this_frame = 0;
    match.record(4, 1).health = 30;
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 30, 2});
    CHECK(match.record(4, 1).health == 0);
    CHECK(match.record(2, first).damage_to_enemies == 20u);
    CHECK(match.record(2, first).kills == 1u);
    CHECK(match.record(2, other).damage_to_enemies == 30u);
    CHECK(match.record(2, other).kills == 1u);

    CHECK(team_turn.shots[0].damage_dealt == 20u);
    CHECK(team_turn.shots[1].damage_dealt == 30u);
    CHECK(team_turn.shots[2].damage_dealt == 0u);
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, first).shots_fired == 1u);
    CHECK(match.record(2, first).shots_missed == 0u);
    CHECK(match.record(2, first).most_damage_in_a_turn == 20);
    CHECK(match.record(2, first).most_kills_in_a_turn == 1);
    CHECK(match.record(2, other).shots_fired == 2u);
    CHECK(match.record(2, other).shots_missed == 1u);
    CHECK(match.record(2, other).most_damage_in_a_turn == 30);
    CHECK(match.record(2, other).most_kills_in_a_turn == 1);
    CHECK(team_turn.turn_damage_dealt[first - 1] == 20u);
    CHECK(team_turn.turn_kills[first - 1] == 1u);
    CHECK(team_turn.turn_damage_dealt[other - 1] == 30u);
    CHECK(team_turn.turn_kills[other - 1] == 1u);
}

TEST_CASE("a simultaneous worm's shots accumulate its turn records", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1, 1});
    match.state.settings.shots_keep_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::BAZOOKA)] = 3;
    start(match, 1);
    match.record(3, 1).health = 0;
    match.record(4, 1).health = 0;

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::HEALTH_LOST, {3, 1, 20, 1});
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(match.record(2, 1).shots_fired == 1u);
    CHECK(match.record(2, 1).shots_missed == 0u);
    CHECK(match.record(2, 1).most_damage_in_a_turn == 20);
    CHECK(match.record(2, 1).most_kills_in_a_turn == 1);

    tell(match, MessageId::HEALTH_LOST, {4, 1, 30, 1});
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, 1).shots_fired == 2u);
    CHECK(match.record(2, 1).shots_missed == 0u);
    CHECK(match.record(2, 1).most_damage_in_a_turn == 50);
    CHECK(match.record(2, 1).most_kills_in_a_turn == 2);
    CHECK(match.record(2, 1).damage_to_enemies == 50u);
    CHECK(match.record(2, 1).kills == 2u);

    // A missed shot counts on its own without changing the turn totals.
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, 1).shots_fired == 3u);
    CHECK(match.record(2, 1).shots_missed == 1u);
    CHECK(match.record(2, 1).most_damage_in_a_turn == 50);
    CHECK(match.record(2, 1).most_kills_in_a_turn == 2);
}

TEST_CASE("a non-holder team's crate shower continues after the holder ends", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    shower_map(match);
    match.state.settings.crate_limit = 4;
    match.state.data.teams.inventories[1].counts[weapon_index(Weapon::CRATE_SHOWER)] = 1;
    start(match, 1);
    match.state.simultaneous_turns.value().teams[0].shot_ended_turn = 1;
    tell(match, MessageId::END_TURN, {1});
    CHECK_FALSE(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));

    update(match);
    CHECK(match.state.simultaneous_turns.value().crate_shower_team == 2u);
    CHECK(match.manager().turn.crate_shower_started == 1u);
    CHECK(match.manager().turn.crate_shower_left == 3u);
    CHECK(match.manager().turn.crate_shower_timer_ms == 4000);
    CHECK(match.state.transient.crate_count == 1u);
    CHECK(match.state.data.teams.inventories[1].counts[weapon_index(Weapon::CRATE_SHOWER)] == 0);

    update(match);
    CHECK(match.manager().turn.crate_shower_timer_ms == 3980);

    // A shower whose owner has no turn does not run.
    TestMatch idle = simultaneous_match({1, 1, 1});
    start(idle, 1);
    idle.manager().turn.crate_shower_left = 1;
    idle.manager().turn.crate_shower_timer_ms = 100;
    idle.state.simultaneous_turns.value().teams[0].shot_ended_turn = 1;
    tell(idle, MessageId::END_TURN, {1});
    update(idle);
    CHECK(idle.manager().turn.crate_shower_timer_ms == 100);
}

TEST_CASE("each team of an online Immediate round has a Crate Shower of its own", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    shower_map(match);
    match.state.setup.network = true;
    match.state.wormhead_rules.value().turn_end = WormheadTurnEndPolicy::IMMEDIATE;
    match.state.settings.crate_limit = 4;
    match.state.settings.utilities_stack = true;
    constexpr std::size_t SHOWER = weapon_index(Weapon::CRATE_SHOWER);
    auto& inventories = match.state.data.teams.inventories;
    inventories[0].counts[SHOWER] = 2;
    inventories[1].counts[SHOWER] = 1;
    start(match, 1);
    update(match);

    // The map has room for one crate. Team 2's shower finds none and is
    // over, and team 1's goes on.
    const auto& showers = match.state.round_gate.showers;
    CHECK(showers[0] == RoundShower{.started = true, .left = 3, .timer_ms = 4000});
    CHECK(showers[1] == RoundShower{.started = true, .left = 0, .timer_ms = 4000});
    CHECK(showers[2] == RoundShower{});
    CHECK(match.manager().turn.crate_shower_started == 0u);
    CHECK(match.state.transient.crate_count == 1u);
    CHECK(inventories[0].counts[SHOWER] == 1);
    CHECK(inventories[1].counts[SHOWER] == 0);

    // A team's second shower waits for another round.
    update(match);
    CHECK(inventories[0].counts[SHOWER] == 1);
    CHECK(showers[0].timer_ms == 3980);
    CHECK(showers[1].timer_ms == 4000);

    // A shower stops with its team's worm, and with its team's turn.
    SimultaneousTeamTurn& first = match.state.simultaneous_turns.value().teams[0];
    first.worm_turn_ended = 1;
    update(match);
    REQUIRE(simultaneous_plays(match.state, 1));
    CHECK(showers[0].timer_ms == 3980);
    first.worm_turn_ended = 0;
    first.shot_ended_turn = 1;
    tell(match, MessageId::END_TURN, {1});
    REQUIRE_FALSE(simultaneous_plays(match.state, 1));
    update(match);
    CHECK(showers[0].timer_ms == 3980);
    CHECK(showers[0].left == 3u);
}

TEST_CASE("inactive simultaneous state does not suppress WA's owed ammo take", "[simultaneous turns]") {
    TestMatch match({1});
    match.state.simultaneous_turns = SimultaneousTurnState{};
    match.state.simultaneous_turns.value().teams[0].reserved_weapon = 1;
    match.team(1).block.ammo_owed = 1;
    match.team(1).block.weapon = Weapon::BAZOOKA;
    match.state.data.teams.inventories[0].counts[1] = 2;
    CHECK_FALSE(take_simultaneous_ammo(match.state, 1));
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(match.state.data.teams.inventories[0].counts[1] == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].reserved_weapon == 1);
    CHECK(match.team(1).block.ammo_owed == 0);
}

TEST_CASE("a real melee push resolves its shooter's shot and does not steal another team's", "[simultaneous turns]") {
    testing::TestWorld match({1, 1});
    configure_simultaneous(match, 2);
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    match.place_worm(1, 1, 20, 30);
    match.place_worm(2, 1, 30, 30);
    start(match, 1);

    // Both teams have fired; team 2's shot is the current source.
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    tell(match, MessageId::WEAPON_USED, {2, 1, 1, 1, 1, 1, 0, 1});
    CHECK(match.state.simultaneous_turns.value().source_team == 2);
    CHECK(match.state.simultaneous_turns.value().source_shot == 1);

    const Strike blow{.x = wh::math::Fixed::from_int(20),
                      .y = wh::math::Fixed::from_int(30),
                      .reach_x = 0x100000,
                      .reach_y = 0x1E0000,
                      .damage = 20,
                      .dx = 0x20000,
                      .dy = -0x30000,
                      .kind = PushKind::FIRE_PUNCH,
                      .layers = layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::MOVING_WORMS),
                      .at_rest_only = true};
    bool struck = false;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { struck = strike(delivery, blow); });
    REQUIRE(struck);
    CHECK(match.record(2, 1).health == 80);
    CHECK(match.record(1, 1).damage_to_enemies == 20u);
    CHECK(match.record(2, 1).damage_to_enemies == 0u);

    const SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    const SimultaneousTeamTurn& first = state.teams[0];
    const SimultaneousTeamTurn& second = state.teams[1];
    REQUIRE(first.shots.size() == 1);
    REQUIRE(second.shots.size() == 1);
    CHECK(first.shots[0].damage_dealt == 20u);
    CHECK(first.shots[0].resolved == 1);
    CHECK(second.shots[0].damage_dealt == 0u);
    CHECK(second.shots[0].resolved == 0);
    // The enclosing source across teams is restored after team 1's attack.
    CHECK(state.source_team == 2);
    CHECK(state.source_shot == 1);
    CHECK(state.source_worm == 1);
    CHECK(state.source_depth == 0);
}

TEST_CASE("a zero-health worm on its last shot is done and cannot move on retreat", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.settings.hurt_keeps_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 1;
    match.state.setup.weapons[1].retreat_time = 3000;
    match.state.setup.weapons[1].shot_limit = 1;
    start(match, 1);
    team_data(match, 2).active_worm = 1;

    tell(match, MessageId::WEAPON_USED, {2, 1, 1, 1, 1, 1, 0, 1});
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    CHECK(team_turn.retreat_active == 1);
    CHECK(team_turn.worm_turn_ended == 0);

    match.record(2, 1).health = 0;
    match.record(2, 1).pending_damage = 10;
    match.state.data.frame.physics_countdown = 0;
    update(match);

    CHECK(match.record(2, 1).pending_damage == 0u);
    CHECK(match.record(2, 1).health == 0);
    CHECK(team_data(match, 2).active_worm == 1);
    CHECK(team_turn.retreat_active == 0);
    CHECK(team_turn.worm_turn_ended == 1);
    CHECK(match.team(2).block.worm_done == 1);
    CHECK(match.worm(2, 1).block.turn_ending == 1u);
    tell(match, MessageId::WALK_LEFT, {2});
    CHECK(match.worm(2, 1).block.left_held == 0u);
}

TEST_CASE("a zero-health worm is ended by timeout instead of retreating", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.settings.retreat_on_timeout = true;
    start(match, 1);
    team_data(match, 2).active_worm = 1;
    match.record(2, 1).health = 0;
    match.manager().turn.turn_time_left_ms = 0;
    update(match);

    CHECK(match.state.simultaneous_turns.value().ending == 1);
    CHECK(match.state.simultaneous_turns.value().teams[0].retreat_active == 1);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_time_total_ms == 0u);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.team(2).block.has_turn == 0);
}

TEST_CASE("nested and cross-team attack scopes restore the previous source", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.settings.shots_keep_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    // Two unresolved shots per team.
    for (std::uint32_t shot = 1; shot <= 2; ++shot) {
        const std::int32_t words = static_cast<std::int32_t>(shot);
        tell(match, MessageId::WEAPON_USED, {1, 1, words, 2, 1, 1, 0, 1});
        tell(match, MessageId::WEAPON_USED, {2, 1, words, 2, 1, 1, 0, 1});
    }
    const SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    REQUIRE(state.teams[0].shots.size() == 2);
    REQUIRE(state.teams[1].shots.size() == 2);

    // A nested attack from the other team advances its own shot but leaves
    // the outer source in place.
    {
        const AttackScope outer(match.state, 1);
        CHECK(state.source_team == 1);
        CHECK(state.source_shot == 1);
        CHECK(state.source_depth == 1);
        {
            const AttackScope inner(match.state, 2);
            CHECK(state.source_team == 2);
            CHECK(state.source_shot == 1);
            CHECK(state.source_depth == 2);
        }
        CHECK(state.source_team == 1);
        CHECK(state.source_shot == 1);
        CHECK(state.source_depth == 1);
        CHECK(state.teams[1].shots[0].resolved == 1);
        CHECK(state.teams[1].shots[1].resolved == 0);
    }
    CHECK(state.source_team == 2);
    CHECK(state.source_shot == 1);
    CHECK(state.source_worm == 1);
    CHECK(state.source_depth == 0);

    // At the top level, advancing to the next shot keeps the new source only
    // for the same team; a cross-team attack restores the prior source.
    SimultaneousTurnState& mutable_state = match.state.simultaneous_turns.value();
    mutable_state.teams[0].shots = {SimultaneousShot{.worm = 1}, SimultaneousShot{.worm = 1}};
    mutable_state.teams[1].shots = {SimultaneousShot{.worm = 1}, SimultaneousShot{.worm = 1}};
    mutable_state.source_team = 2;
    mutable_state.source_shot = 1;
    mutable_state.source_worm = 1;
    mutable_state.source_depth = 0;
    {
        const AttackScope cross(match.state, 1);
        CHECK(state.source_team == 1);
        CHECK(state.source_shot == 1);
        CHECK(state.source_depth == 1);
    }
    CHECK(state.source_team == 2);
    CHECK(state.source_shot == 1);
    CHECK(state.source_worm == 1);
    CHECK(state.source_depth == 0);
    CHECK(state.teams[0].shots[0].resolved == 1);
    CHECK(state.teams[0].shots[1].resolved == 0);

    mutable_state.teams[0].shots = {SimultaneousShot{.worm = 1}, SimultaneousShot{.worm = 1}};
    mutable_state.source_team = 1;
    mutable_state.source_shot = 1;
    mutable_state.source_worm = 1;
    mutable_state.source_depth = 0;
    {
        const AttackScope same(match.state, 1);
        CHECK(state.source_team == 1);
        CHECK(state.source_shot == 1);
        CHECK(state.source_depth == 1);
    }
    CHECK(state.source_team == 1);
    CHECK(state.source_shot == 2);
    CHECK(state.source_worm == 1);
    CHECK(state.source_depth == 0);
}

TEST_CASE("out-of-order projectile damage binds to the shooter's own shot", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.state.settings.shots_keep_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    const std::uint32_t first = team_data(match, 2).active_worm;
    REQUIRE(first >= 1);
    REQUIRE(first <= 2);
    const std::uint32_t other = first == 1 ? 2u : 1u;
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(first), 1, 1, 1, 1, 0, 1});
    tell(match, MessageId::NEXT_WORM, {2});
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(other), 1, 1, 1, 1, 0, 1});
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    REQUIRE(team_turn.shots.size() == 2);
    const auto damage_shot = [&](std::uint32_t worm, std::int32_t damage) {
        const AttackBinding binding(match.state, worm);
        const AttackScope scope(match.state, 2);
        tell(match, MessageId::HEALTH_LOST, {1, 1, damage, 1});
    };

    // The later worm's projectile resolves first.
    damage_shot(other, 30);
    CHECK(team_turn.shots[1].damage_dealt == 30u);
    CHECK(team_turn.shots[1].resolved == 1);
    CHECK(team_turn.shots[0].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 0);
    CHECK(match.record(2, other).damage_to_enemies == 30u);
    CHECK(match.record(2, first).damage_to_enemies == 0u);

    damage_shot(first, 20);
    CHECK(team_turn.shots[0].damage_dealt == 20u);
    CHECK(team_turn.shots[0].resolved == 1);
    CHECK(match.record(2, first).damage_to_enemies == 20u);
    CHECK(match.record(2, other).damage_to_enemies == 30u);
    CHECK(match.record(1, 1).damage_received == 50u);

    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, first).shots_fired == 1u);
    CHECK(match.record(2, first).shots_missed == 0u);
    CHECK(match.record(2, first).most_damage_in_a_turn == 20);
    CHECK(match.record(2, other).shots_fired == 1u);
    CHECK(match.record(2, other).shots_missed == 0u);
    CHECK(match.record(2, other).most_damage_in_a_turn == 30);
}

TEST_CASE("a multi-explosion shot keeps its damage on one shot through every blast", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 2});
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.state.settings.shots_keep_turn = true;
    match.state.settings.hurt_keeps_turn = true;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    const std::uint32_t first = team_data(match, 2).active_worm;
    REQUIRE(first >= 1);
    REQUIRE(first <= 2);
    const std::uint32_t other = first == 1 ? 2u : 1u;
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(first), 1, 1, 1, 1, 0, 1});
    tell(match, MessageId::NEXT_WORM, {2});
    tell(match, MessageId::WEAPON_USED, {2, static_cast<std::int32_t>(other), 1, 1, 1, 1, 0, 1});
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[1];
    REQUIRE(team_turn.shots.size() == 2);
    CHECK(team_turn.shots[0].worm == first);
    CHECK(team_turn.shots[1].worm == other);
    match.record(1, 1).health = 1000;
    match.record(1, 1).control_state = WormState::IDLE;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::IDLE);
    for (const std::uint32_t worm : {first, other}) {
        match.record(2, worm).control_state = WormState::KAMIKAZE;
        match.worm(2, worm).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    }

    const AttackBinding binding(match.state, first);
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 20, 2});
    CHECK(team_turn.shots[0].damage_dealt == 20u);
    CHECK(team_turn.shots[0].resolved == 1);
    CHECK(team_turn.shots[0].finalized == 0);
    CHECK(team_turn.shots[1].damage_dealt == 0u);
    CHECK(team_turn.shots[1].resolved == 0);
    CHECK(match.record(2, first).damage_to_enemies == 20u);
    CHECK(match.record(2, other).damage_to_enemies == 0u);

    match.record(1, 1).control_state = WormState::IDLE;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::IDLE);
    match.worm(1, 1).block.struck_this_frame = 0;
    tell(match, MessageId::PUSH, {0, 0, 0, 0, 0, 30, 2});
    CHECK(team_turn.shots[0].damage_dealt == 50u);
    CHECK(team_turn.shots[0].resolved == 1);
    CHECK(team_turn.shots[0].finalized == 0);
    CHECK(team_turn.shots[1].damage_dealt == 0u);
    CHECK(team_turn.shots[1].resolved == 0);
    CHECK(match.record(2, first).damage_to_enemies == 50u);
    CHECK(match.record(2, other).damage_to_enemies == 0u);
    CHECK(match.record(1, 1).damage_received == 50u);

    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(2, first).shots_fired == 1u);
    CHECK(match.record(2, first).shots_missed == 0u);
    CHECK(match.record(2, first).most_damage_in_a_turn == 50);
    CHECK(match.record(2, other).shots_fired == 1u);
    CHECK(match.record(2, other).shots_missed == 1u);
    CHECK(match.record(2, other).most_damage_in_a_turn == 0);
}

TEST_CASE("an environmental blast damages without stealing a team's shot", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[0];
    REQUIRE(team_turn.shots.size() == 1);

    {
        const AttackBinding binding(match.state, 1, true);
        const AttackScope scope(match.state, 1);
        CHECK(match.state.simultaneous_turns.value().source_environmental == 1);
        tell(match, MessageId::HEALTH_LOST, {2, 1, 25, 1});
    }
    CHECK(match.record(2, 1).damage_received == 25u);
    CHECK(team_turn.damage_dealt == 0u);
    CHECK(team_turn.kills == 0u);
    CHECK(team_turn.shots[0].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 0);
    CHECK(team_turn.shots[0].finalized == 0);
    CHECK(match.state.simultaneous_turns.value().source_environmental == 0);
    CHECK(match.state.simultaneous_turns.value().source_team == 1);
    CHECK(match.state.simultaneous_turns.value().source_shot == 1);
}

TEST_CASE("an allied ammo race while charging does not put the weapon away into retreat", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.set_alliance(2, 0);
    match.state.data.teams.inventories[0].counts[1] = 1;
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = 0;
    weapon.options = std::to_underlying(FiringMode::CHARGED);
    weapon.parameter = 1;
    weapon.shot_limit = 1;
    weapon.ends_turn = 1;
    weapon.starts_retreat = 1;
    weapon.retreat_time = 3000;
    start(match, 1);

    // Team 2 starts charging while the shared last shot is still available.
    Worm& charging = match.worm(2, 1);
    charging.block.weapon = 1;
    charging.block.shots = 1;
    charging.block.shot_limit = 1;
    charging.block.burst_shots = 1;
    charging.block.burst_length = 1;
    charging.block.active = 1;
    charging.block.fire_delay = 0;
    charging.entity.block.state = std::to_underlying(WormState::FIRING);
    CHECK(simultaneous_shot_available(match.state, 2, Weapon::BAZOOKA));

    // The allied team fires first and reserves the shared last ammo.
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    CHECK(match.state.data.teams.inventories[0].counts[1] == 0);
    CHECK_FALSE(simultaneous_shot_available(match.state, 2, Weapon::BAZOOKA));

    match.call(match.worm_id(2, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            tick_firing(object, delivery);
        }
    });
    CHECK(charging.block.shots == 0u);
    CHECK(charging.block.weapon == 1u);
    CHECK(charging.entity.block.state == std::to_underlying(WormState::AIMING));
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    CHECK(match.state.simultaneous_turns.value().teams[1].fired == 0);
    CHECK(match.events.told<WeaponPutAway>().empty());

    // A firing state that reached the queue without its shot counted is put
    // back to idle without taking the count below zero.
    charging.block.active = 0;
    charging.block.fire_delay = 0;
    charging.entity.block.state = std::to_underlying(WormState::FIRING);
    match.call(match.worm_id(2, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            tick_firing(object, delivery);
        }
    });
    CHECK(charging.block.shots == 0u);
    CHECK(charging.block.weapon == 1u);
    CHECK(charging.entity.block.state == std::to_underlying(WormState::IDLE));
    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    CHECK(match.events.told<WeaponPutAway>().empty());
}

namespace {

// A small simultaneous world with room for fire and mine entities, two worms
// ten pixels apart, and team 1's shot open.
struct BlastScene : testing::TestWorld {
    ObjectId fires = NO_OBJECT;

    BlastScene(std::initializer_list<int> per_team = {1, 1}) : testing::TestWorld(per_team) {
        configure_simultaneous(*this, per_team.size());
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slots[1] = 10;
        state.data.handles.free_slot_count = 2;
        state.setup.shapes[9] = testing::solid_shape(1, 1);
        state.setup.shapes[5] = testing::solid_shape(1, 1);
        state.settings.max_fires = 4;
        state.settings.max_mines = 4;
        ShuffleBag& dud = state.data.random.bags[0];
        dud.entries[0] = 1;
        dud.remaining = 1;
        EventListener listener{};
        listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::FIRES)};
        fires = state.objects.add(root, listener);
        EventListener launcher{};
        launcher.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
        state.objects.add(root, launcher);
        state.setup.weapons[1].ends_turn = 1;
        state.setup.weapons[1].starts_retreat = 0;
        if (per_team.size() >= 1) {
            place_worm(1, 1, 5, 5);
        }

        if (per_team.size() >= 2) {
            place_worm(2, 1, 20, 20);
        }
    }

    void open_shot() {
        start(*this, 1);
        tell(*this, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    }

    ObjectId spawn_crate_at(std::int32_t x, std::int32_t y) {
        CrateContents contents{};
        contents.kind = CrateKind::HEALTH;
        contents.drop_x = wh::math::Fixed::from_int(x);
        contents.drop_y = wh::math::Fixed::from_int(y);
        ObjectId id = NO_OBJECT;
        call(root, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                id = spawn_crate(delivery, contents, CrateEntry::PARACHUTE);
            }
        });
        return id;
    }

    void check_unstolen() {
        SimultaneousTeamTurn& turn = state.simultaneous_turns.value().teams[0];
        const std::uint32_t received = record(2, 1).damage_received;
        CHECK(received > 0u);
        CHECK(turn.damage_dealt == 0u);
        CHECK(turn.kills == 0u);
        REQUIRE(turn.shots.size() == 1);
        CHECK(turn.shots[0].damage_dealt == 0u);
        CHECK(turn.shots[0].resolved == 0);
        CHECK(turn.shots[0].finalized == 0);
    }
};

}  // namespace

TEST_CASE("death, oil-drum and mine blasts do not steal a simultaneous shot", "[simultaneous turns]") {
    // A worm's death explosion carries its own team, but is environmental.
    {
        BlastScene scene;
        scene.place_worm(1, 1, 20, 10);
        scene.place_worm(2, 1, 20, 20);
        scene.open_shot();
        scene.call(scene.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { blow_up(scene.worm(1, 1), delivery); });
        scene.check_unstolen();
    }

    // An oil drum's blast carries the team that set it off.
    {
        BlastScene scene;
        scene.open_shot();
        const ObjectId drum = construct_oil_drum(scene.state, scene.root, wh::math::Fixed::from_int(20),
                                                 wh::math::Fixed::from_int(10), false);
        scene.state.objects.get<OilDrum>(drum).entity.block.state = 1;
        scene.state.objects.get<OilDrum>(drum).block.set_off_by = 1;
        scene.deliver(drum, Message{.id = MessageId::FRAME});
        CHECK(scene.state.objects.at(drum).removed);
        scene.check_unstolen();
    }

    // A mine's blast carries its launch team.
    {
        BlastScene scene;
        scene.open_shot();
        const MineSettings settings{.trigger_radius = 48,
                                    .arm_ms = 0,
                                    .target_layers = 0x3C,
                                    .fuse_ms = 20,
                                    .unknown_1 = 0,
                                    .unknown_2 = 100,
                                    .strength = 50,
                                    .unknown_3 = 0};
        const MineLaunch launch{.team = 1,
                                .worm = 0,
                                .x = wh::math::Fixed::from_int(20),
                                .y = wh::math::Fixed::from_int(10),
                                .speed_x = {},
                                .speed_y = {},
                                .shot = {}};
        const ObjectId mine = construct_mine(scene.state, scene.root, settings, launch, false, true);
        Mine& placed = scene.state.objects.get<Mine>(mine);
        placed.block.set_off = 1;
        placed.block.fuse_ms = 20;
        scene.deliver(mine, Message{.id = MessageId::FRAME});
        CHECK(scene.state.objects.at(mine).removed);
        scene.check_unstolen();
    }
}

TEST_CASE("failed in-flight launches after an allied ammo race keep the weapon and shot count",
          "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.set_alliance(2, 0);
    match.state.data.teams.inventories[0].counts[1] = 1;
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.ends_turn = 1;
    weapon.starts_retreat = 0;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});

    Worm& worm = match.worm(2, 1);
    worm.block.weapon = 1;
    worm.block.shot_limit = 1;
    worm.block.burst_shots = 1;
    worm.block.burst_length = 1;
    worm.block.active = 1;
    worm.entity.block.speed_x = wh::math::Fixed::from_int(1);
    worm.entity.block.speed_y = {};
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    const auto reset = [&] {
        worm.block.shots = 0;
        worm.block.weapon_power = {};
        worm.block.burst_length = 1;
        worm.entity.block.state = std::to_underlying(WormState::IDLE);
    };
    const auto invoke = [&](auto function) {
        match.call(match.worm_id(2, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                function(object, delivery);
            }
        });
    };

    reset();
    invoke(drop_charged_shot);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);

    reset();
    bool dropped = true;
    match.call(match.worm_id(2, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            dropped = drop_placed_weapon(object, delivery);
        }
    });
    CHECK_FALSE(dropped);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);

    reset();
    invoke(fire_targeted_in_flight);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);

    reset();
    invoke(use_in_place_in_flight);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);

    // A falling worm's parachute and a repeat burst take the same guarded
    // path instead of putting the weapon away into a retreat.
    worm.block.active = 0;
    reset();
    invoke(open_parachute);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);
    CHECK(worm.entity.block.state == std::to_underlying(WormState::IDLE));

    reset();
    worm.block.repeat_count = 1;
    worm.block.repeat_number = 0;
    worm.block.repeat_delay_ms = 0;
    invoke(tick_repeats);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);
    CHECK(worm.block.repeat_count == 0u);
    CHECK(worm.block.repeat_number == 0u);
    CHECK(worm.entity.block.state == std::to_underlying(WormState::IDLE));

    // While the worm still has the turn, its failed repeat leaves no aiming
    // state behind when there is no weapon left.
    worm.block.active = 1;
    reset();
    worm.block.repeat_count = 1;
    worm.block.repeat_number = 0;
    worm.block.repeat_delay_ms = 0;
    invoke(tick_repeats);
    CHECK(worm.block.repeat_count == 0u);
    CHECK(worm.block.repeat_number == 0u);
    CHECK(worm.entity.block.state == std::to_underlying(WormState::IDLE));
    worm.block.active = 0;

    // A bungee off a ledge takes the same availability guard.
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::BUNGEE);
    worm.block.has_turn = 1;
    worm.block.turn_ending = 0;
    reset();
    invoke(bungee_off_ledge);
    CHECK(worm.block.shots == 0u);
    CHECK(worm.block.weapon == 1u);
    CHECK(worm.entity.block.state == std::to_underlying(WormState::IDLE));

    CHECK(match.state.simultaneous_turns.value().teams[1].retreat_active == 0);
    CHECK(match.state.simultaneous_turns.value().teams[1].shots.empty());
    CHECK(match.events.told<WeaponPutAway>().empty());
}

TEST_CASE("a real fire's push resolves its shooter's shot and does not steal another team's", "[simultaneous turns]") {
    BlastScene scene;
    scene.place_worm(1, 1, 0, 0);
    scene.place_worm(2, 1, 20, 20);
    scene.open_shot();
    tell(scene, MessageId::WEAPON_USED, {2, 1, 1, 1, 1, 1, 0, 1});
    SimultaneousTurnState& state = scene.state.simultaneous_turns.value();
    REQUIRE(state.source_team == 2);
    REQUIRE(state.source_shot == 1);

    const FireLaunch launch{.x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(20),
                            .speed_x = {},
                            .speed_y = {},
                            .spread_way = 0,
                            .unknown_1 = 0,
                            .damage = 1,
                            .lifetime_ms = 1000,
                            .spread_ms = 100,
                            .generations = 0,
                            .lasting = 0,
                            .team = 1};
    const ObjectId fire = construct_fire(scene.state, launch);
    REQUIRE(fire != NO_OBJECT);
    scene.state.data.frame.frame = 1;
    scene.deliver(fire, Message{.id = MessageId::FRAME});

    CHECK(scene.worm(2, 1).block.recent_hits == 1);
    CHECK(scene.record(2, 1).health == 99);
    CHECK(scene.record(2, 1).pending_damage == 1u);
    CHECK(scene.record(2, 1).damage_received == 1u);
    CHECK(state.teams[0].shots[0].damage_dealt == 1u);
    CHECK(state.teams[0].shots[0].resolved == 1);
    CHECK(state.teams[1].shots[0].damage_dealt == 0u);
    CHECK(state.teams[1].shots[0].resolved == 0);
    CHECK(state.source_team == 2);
    CHECK(state.source_shot == 1);
    CHECK(state.source_worm == 1);
    CHECK(state.source_depth == 0);
}

TEST_CASE("simultaneous attack bindings and scopes cover inactive and fallback paths", "[simultaneous turns]") {
    TestMatch inactive({1});
    {
        const AttackBinding binding(inactive.state, 1);
        CHECK_FALSE(inactive.state.simultaneous_turns.has_value());
    }
    {
        const AttackScope scope(inactive.state, 1);
        CHECK_FALSE(inactive.state.simultaneous_turns.has_value());
    }

    // Active rules without a live side state leave the binding inactive.
    TestMatch no_side = simultaneous_match({1});
    no_side.state.simultaneous_turns.reset();
    {
        const AttackBinding binding(no_side.state, 1);
        CHECK_FALSE(no_side.state.simultaneous_turns.has_value());
    }

    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    REQUIRE(state.teams[0].shots.size() == 1);
    REQUIRE(state.source_team == 1);
    REQUIRE(state.source_shot == 1);

    {
        const AttackBinding binding(match.state, 9);
        CHECK(state.attack_worm == 0u);
        CHECK(state.attack_environmental == 0u);
    }
    {
        const AttackBinding binding(match.state, 1, true);
        CHECK(state.attack_worm == 0u);
        CHECK(state.attack_team == 0u);
        CHECK(state.attack_environmental == 1u);
        const AttackScope scope(match.state, 0);
        CHECK(state.source_team == 1u);
        CHECK(state.source_worm == 1u);
        CHECK(state.source_shot == 0u);
        CHECK(state.source_environmental == 1u);
        CHECK(state.source_depth == 1u);
    }
    CHECK(state.attack_worm == 0u);
    CHECK(state.attack_team == 0u);
    CHECK(state.attack_environmental == 0u);
    CHECK(state.source_team == 1u);
    CHECK(state.source_shot == 1u);
    CHECK(state.source_worm == 1u);
    CHECK(state.source_environmental == 0u);
    CHECK(state.source_depth == 0u);

    // An environmental binding of a valid source team overrides the blast's
    // team; one with no worm, or a team past the slots, falls back.
    {
        const AttackBinding binding(match.state, 1, true, 2, false);
        CHECK(state.attack_worm == 1u);
        CHECK(state.attack_team == 2u);
        CHECK(state.attack_environmental == 1u);
        const AttackScope scope(match.state, 1);
        CHECK(state.source_team == 2u);
        CHECK(state.source_worm == 1u);
        CHECK(state.source_shot == 0u);
        CHECK(state.source_environmental == 1u);
    }
    CHECK(state.source_team == 1u);
    CHECK(state.source_worm == 1u);
    CHECK(state.source_shot == 1u);
    CHECK(state.attack_team == 0u);
    {
        const AttackBinding binding(match.state, 1, true, 9, false);
        CHECK(state.attack_worm == 0u);
        CHECK(state.attack_team == 0u);
        CHECK(state.attack_environmental == 1u);
    }
    {
        const AttackBinding binding(match.state, 0, true, 1, false);
        CHECK(state.attack_worm == 0u);
        CHECK(state.attack_team == 0u);
        CHECK(state.attack_environmental == 1u);
    }

    // One marked to preserve keeps the enclosing source even when the blast
    // has a team; a team without a shooter preserves it too.
    {
        const AttackBinding binding(match.state, 0, true, 0, true);
        CHECK(state.attack_environmental == 2u);
        const AttackScope scope(match.state, 1);
        CHECK(state.source_team == 1u);
        CHECK(state.source_worm == 1u);
        CHECK(state.source_shot == 0u);
        CHECK(state.source_environmental == 1u);
    }
    state.teams[0].shooter_worm = 0;
    {
        const AttackBinding binding(match.state, 0, true);
        const AttackScope scope(match.state, 1);
        CHECK(state.source_team == 1u);
        CHECK(state.source_worm == 1u);
        CHECK(state.source_shot == 0u);
        CHECK(state.source_environmental == 1u);
    }
    state.teams[0].shooter_worm = 1;

    // A non-environmental attack for no team keeps a source with no shot.
    {
        const AttackScope scope(match.state, 0);
        CHECK(state.source_team == 0u);
        CHECK(state.source_worm == 0u);
        CHECK(state.source_shot == 0u);
        CHECK(state.source_environmental == 0u);
        CHECK(state.source_depth == 1u);
    }
    CHECK(state.source_team == 1u);
    CHECK(state.source_worm == 1u);
    CHECK(state.source_shot == 1u);
    CHECK(state.source_depth == 0u);

    restore_simultaneous_source(match.state, 0, 0, 0, 0);
    CHECK(state.source_team == 0u);
    CHECK(state.source_worm == 0u);
    CHECK(state.source_shot == 0u);
    CHECK(state.source_depth == 0u);

    // A nameless attack falls back to oldest unresolved; invalid and unknown
    // worms fall back the same way, while a known worm with no shot keeps its
    // own name without taking another worm's shot.
    CHECK(begin_simultaneous_attack(match.state, 1) == 1u);
    restore_simultaneous_source(match.state, 0, 0, 0, 0);
    CHECK(begin_simultaneous_attack(match.state, 1, 9) == 1u);
    restore_simultaneous_source(match.state, 0, 0, 0, 0);
    CHECK(begin_simultaneous_attack(match.state, 1, 2) == 0u);
    CHECK(state.source_team == 1u);
    CHECK(state.source_worm == 2u);
    restore_simultaneous_source(match.state, 0, 0, 0, 0);
    CHECK(begin_simultaneous_attack(match.state, 2, 9) == 0u);
    CHECK(state.source_team == 2u);
    CHECK(state.source_worm == state.teams[1].shooter_worm);
    restore_simultaneous_source(match.state, 0, 0, 0, 0);

    state.teams[0].shots = {SimultaneousShot{.worm = 1}, SimultaneousShot{.worm = 2, .finalized = 1},
                            SimultaneousShot{.worm = 2}};
    CHECK(begin_simultaneous_attack(match.state, 1, 2) == 3u);
    state.source_environmental = 1;
    CHECK_FALSE(add_simultaneous_shot_damage(match.state, 1, 2, 10, false));
    restore_simultaneous_source(match.state, 0, 0, 0, 0);

    restore_simultaneous_source(match.state, 1, 1, 1, 0, true);
    CHECK(state.source_environmental == 1u);
    restore_simultaneous_source(match.state, 1, 1, 1, 0, false);
    CHECK(state.source_environmental == 0u);

    TestMatch empty = simultaneous_match({1});
    start(empty, 1);
    SimultaneousTurnState& empty_state = empty.state.simultaneous_turns.value();
    empty_state.teams[0].shooter_worm = 2;
    CHECK(begin_simultaneous_attack(empty.state, 1, 9) == 0u);
    CHECK(empty_state.source_team == 1u);
    CHECK(empty_state.source_shot == 0u);
    CHECK(empty_state.source_worm == 2u);

    // A direct push while the side state exists but the rules are no longer
    // simultaneous leaves the side source alone.
    TestMatch inactive_rules = simultaneous_match({1, 1});
    start(inactive_rules, 1);
    inactive_rules.record(2, 1).control_state = WormState::KAMIKAZE;
    inactive_rules.worm(2, 1).entity.block.state = std::to_underlying(WormState::KAMIKAZE);
    inactive_rules.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = WormheadTurnEndPolicy::SETTLE};
    if (!inactive_rules.state.simultaneous_turns.has_value()) {
        FAIL("the simultaneous side state should exist");
        return;
    }

    const SimultaneousTurnState& before = *inactive_rules.state.simultaneous_turns;
    const std::uint8_t source_team = before.source_team;
    inactive_rules.deliver(
        inactive_rules.worm_id(2, 1),
        Message{.id = MessageId::PUSH, .payload = payload_of({0, 0, 0, 0, 0, 0, 1}), .size = PAYLOAD_SIZE});
    CHECK(inactive_rules.state.simultaneous_turns->source_team == source_team);
}

namespace {

// A team's shot opens in the window: a turn-ending use at its limit, with no
// retreat. Its `used` word keeps the shot limit reached, so no WormDone is
// sent while tests choose the worm explicitly.
void open_team_shot(TestMatch& match, std::uint32_t team, std::uint32_t worm) {
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.ends_turn = 1;
    weapon.starts_retreat = 0;
    weapon.shot_limit = 1;
    tell(match, MessageId::WEAPON_USED,
         {static_cast<std::int32_t>(team), static_cast<std::int32_t>(worm), 1, 1, 1, 1, 0, 1});
}

ShotConfig plain_blast_shot(std::int32_t size) {
    ShotConfig shot{};
    shot.flight = Flight::BALLISTIC;
    shot.explosion_size = size;
    shot.explosion_size_variance = 0;
    shot.explosion_push_percent = 100;
    shot.explosion_drop_percent = 0;
    shot.fuse_ms = 0;
    shot.speed_percent = 100;
    shot.gravity_percent = 100;
    shot.bounce_percent = 30;
    return shot;
}

WeaponDef weapon_with_shots(const ShotConfig& first, const ShotConfig& second = {},
                            const std::array<std::int32_t, 7>& fragments = {}) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::AIMED;
    weapon.options = std::to_underlying(FiringMode::CHARGED);
    weapon.parameter = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) {
        launch.shots.shape = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
        launch.shots.first_shot = first;
        launch.shots.second_shot = second;
        launch.shots.fragments = fragments;
    });
    return weapon;
}

LaunchParams launch_at_shot(std::int32_t team, std::int32_t worm, std::int32_t x, std::int32_t y) {
    LaunchParams launch{};
    launch.team = team;
    launch.worm = worm;
    launch.x = wh::sim::testing::px(x);
    launch.y = wh::sim::testing::px(y);
    launch.target_x = wh::sim::testing::px(x);
    launch.target_y = wh::sim::testing::px(y);
    return launch;
}

WeaponDef dragon_ball_weapon(std::int32_t range_ms) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::DRAGON_BALL);
    weapon.options = 7;
    weapon.parameter = 3;
    wh::sim::testing::put_word(weapon, 0x40, 11);
    wh::sim::testing::put_word(weapon, 0x44, 30);
    wh::sim::testing::put_word(weapon, 0x48, 90);
    wh::sim::testing::put_word(weapon, 0x4C, 50);
    wh::sim::testing::put_word(weapon, 0x50, range_ms);
    return weapon;
}

// A match with a launcher (registry keys (0, 25)), free handles, and the
// arrow shapes: enough for the weapons' own constructors and for real
// projectile explosions.
struct WeaponField : testing::TestWorld {
    ObjectId launcher = NO_OBJECT;

    WeaponField(std::initializer_list<int> per_team) : testing::TestWorld(per_team) {
        configure_simultaneous(*this, per_team.size());
        EventListener listener{};
        listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
        launcher = state.objects.add(root, listener);
        for (std::uint32_t slot = 0; slot < 4; ++slot) {
            state.data.handles.free_slots[slot] = 9 + slot;
        }
        state.data.handles.free_slot_count = 4;
        state.settings.entity_friction = 0x10000;
        state.setup.map_width = 1920;
        state.setup.side_limit = 2000;
        state.setup.map_left = wh::sim::testing::px(0);
        state.setup.map_right = wh::sim::testing::px(64);
        state.setup.shapes[6] = CollisionShape{.mask = testing::empty_mask(1, 1)};
        state.setup.shapes[7] = testing::solid_shape(1, 1);

        for (std::size_t sector = 0; sector < 32; ++sector) {
            CollisionShape ahead = testing::solid_shape(1, 1);
            ahead.hot_x = -1;
            state.setup.shapes[10 + sector] = ahead;
        }
    }

    ObjectId launch_projectile_for(std::uint32_t team, std::uint32_t worm, const WeaponDef& weapon,
                                   const LaunchParams& launch) {
        const std::size_t before = state.objects.size();
        call(worm_id(team, worm), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                launch_projectile(delivery, weapon, launch);
            }
        });
        return state.objects.size() > before ? std::prev(state.objects.end())->id : NO_OBJECT;
    }

    ObjectId shoot_arrow_for(std::uint32_t team, std::uint32_t worm, std::int32_t x, std::int32_t y, std::int32_t dx,
                             std::int32_t dy) {
        WeaponDef longbow{};
        longbow.aim_style = AimStyle::AIMED;
        longbow.options = std::to_underlying(FiringMode::FIXED_SPEED);
        longbow.parameter = 15;
        LaunchParams launch{};
        launch.team = static_cast<std::int32_t>(team);
        launch.worm = static_cast<std::int32_t>(worm);
        launch.x = wh::sim::testing::px(x);
        launch.y = wh::sim::testing::px(y);
        launch.speed_x = wh::sim::testing::px(dx);
        launch.speed_y = wh::sim::testing::px(dy);
        const std::size_t before = state.objects.size();
        call(worm_id(team, worm), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                shoot_arrow(delivery, longbow, launch);
            }
        });
        return state.objects.size() > before ? std::prev(state.objects.end())->id : NO_OBJECT;
    }

    ObjectId throw_ball_for(std::uint32_t team, std::uint32_t worm, std::int32_t x, std::int32_t y,
                            const WeaponDef& weapon) {
        LaunchParams launch = launch_at_shot(static_cast<std::int32_t>(team), static_cast<std::int32_t>(worm), x, y);
        const std::size_t before = state.objects.size();
        call(worm_id(team, worm), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                throw_dragon_ball(delivery, weapon, launch);
            }
        });
        return state.objects.size() > before ? std::prev(state.objects.end())->id : NO_OBJECT;
    }

    void explode_now(ObjectId id) {
        set_shot_state(state.objects.get<Projectile>(id).entity.block, ProjectileState::EXPLODING);
        deliver(id, Message{.id = MessageId::FRAME});
    }
};

}  // namespace

TEST_CASE("a real arrow push resolves its shooter's shot and not another team's", "[simultaneous turns]") {
    WeaponField field({1, 2});
    field.state.settings.worm_select = WormSelect::CHOSEN;
    field.state.settings.shots_keep_turn = true;
    field.place_worm(1, 1, 21, 20);
    start(field, 1);
    open_team_shot(field, 1, 1);
    open_team_shot(field, 2, 1);
    REQUIRE(field.state.simultaneous_turns.value().teams[0].shots.size() == 1);
    REQUIRE(field.state.simultaneous_turns.value().teams[1].shots.size() == 1);

    // The arrow starts a pixel left of the target and strikes it as it starts.
    const ObjectId arrow = field.shoot_arrow_for(2, 1, 20, 20, 4, 0);
    REQUIRE(arrow != NO_OBJECT);
    CHECK(field.state.objects.at(arrow).removed);
    CHECK(field.record(1, 1).health == 85);
    CHECK(field.record(2, 1).damage_to_enemies == 15u);
    CHECK(field.record(1, 1).damage_to_enemies == 0u);
    const SimultaneousTurnState& state = field.state.simultaneous_turns.value();
    CHECK(state.teams[1].shots[0].damage_dealt == 15u);
    CHECK(state.teams[1].shots[0].resolved == 1);
    CHECK(state.teams[0].shots[0].damage_dealt == 0u);
    CHECK(state.teams[0].shots[0].resolved == 0);

    // A removed shooter hears none of its call path.
    field.state.objects.remove(field.worm_id(2, 1));
    CHECK(field.shoot_arrow_for(2, 1, 20, 20, 4, 0) == NO_OBJECT);
}

TEST_CASE("a real Dragon Ball push resolves its shooter's shot and not another team's", "[simultaneous turns]") {
    WeaponField field({1, 2});
    field.state.settings.worm_select = WormSelect::CHOSEN;
    field.state.settings.shots_keep_turn = true;
    field.place_worm(1, 1, 20, 20);
    start(field, 1);
    open_team_shot(field, 1, 1);
    open_team_shot(field, 2, 1);

    const ObjectId ball = field.throw_ball_for(2, 1, 20, 20, dragon_ball_weapon(1000));
    REQUIRE(ball != NO_OBJECT);
    field.deliver(ball, Message{.id = MessageId::FRAME});
    CHECK(field.state.objects.at(ball).removed);
    CHECK(field.record(1, 1).health == 70);
    CHECK(field.record(2, 1).damage_to_enemies == 30u);
    CHECK(field.record(1, 1).damage_to_enemies == 0u);
    const SimultaneousTurnState& state = field.state.simultaneous_turns.value();
    CHECK(state.teams[1].shots[0].damage_dealt == 30u);
    CHECK(state.teams[1].shots[0].resolved == 1);
    CHECK(state.teams[0].shots[0].damage_dealt == 0u);
    CHECK(state.teams[0].shots[0].resolved == 0);

    field.state.objects.remove(field.worm_id(2, 1));
    CHECK(field.throw_ball_for(2, 1, 20, 20, dragon_ball_weapon(1000)) == NO_OBJECT);
}

TEST_CASE("a crate's real blast does not steal a simultaneous shot", "[simultaneous turns]") {
    BlastScene scene;
    scene.open_shot();
    const ObjectId crate = scene.spawn_crate_at(20, 10);
    REQUIRE(crate != NO_OBJECT);
    scene.deliver(crate,
                  Message{.id = MessageId::PUSH, .payload = payload_of({0, 0, 0, 0, 0, 0, 1}), .size = PAYLOAD_SIZE});
    CHECK(scene.state.objects.get<Crate>(crate).block.blown_up_by == 1);
    scene.deliver(crate, Message{.id = MessageId::FRAME});
    CHECK(scene.state.objects.at(crate).removed);
    scene.deliver(crate, Message{.id = MessageId::FRAME});
    scene.check_unstolen();

    // A removed holder hears none of its spawn call path.
    scene.state.objects.remove(scene.root);
    CHECK(scene.spawn_crate_at(20, 10) == NO_OBJECT);
}

TEST_CASE("real projectiles resolving out of order reach their own shooters' shots", "[simultaneous turns]") {
    WeaponField field({1, 2});
    field.state.settings.worm_select = WormSelect::CHOSEN;
    field.state.settings.shots_keep_turn = true;
    field.place_worm(1, 1, 20, 20);
    start(field, 1);
    const std::uint32_t first = team_data(field, 2).active_worm;
    REQUIRE(first >= 1);
    REQUIRE(first <= 2);
    const std::uint32_t other = first == 1 ? 2u : 1u;
    open_team_shot(field, 1, 1);
    open_team_shot(field, 2, first);
    tell(field, MessageId::NEXT_WORM, {2});
    open_team_shot(field, 2, other);
    SimultaneousTeamTurn& team_turn = field.state.simultaneous_turns.value().teams[1];
    REQUIRE(team_turn.shots.size() == 2);
    REQUIRE(team_turn.shots[0].worm == first);
    REQUIRE(team_turn.shots[1].worm == other);

    const WeaponDef weapon = weapon_with_shots(plain_blast_shot(20));
    const ObjectId shot_first =
        field.launch_projectile_for(2, first, weapon, launch_at_shot(2, static_cast<std::int32_t>(first), 20, 20));
    const ObjectId shot_other =
        field.launch_projectile_for(2, other, weapon, launch_at_shot(2, static_cast<std::int32_t>(other), 20, 20));
    REQUIRE(shot_first != NO_OBJECT);
    REQUIRE(shot_other != NO_OBJECT);

    field.explode_now(shot_other);
    CHECK(field.record(1, 1).health == 80);
    CHECK(field.record(2, other).damage_to_enemies == 20u);
    CHECK(field.record(2, first).damage_to_enemies == 0u);
    CHECK(team_turn.shots[1].damage_dealt == 20u);
    CHECK(team_turn.shots[1].resolved == 1);
    CHECK(team_turn.shots[0].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 0);
    CHECK(field.state.simultaneous_turns.value().teams[0].shots[0].damage_dealt == 0u);

    field.explode_now(shot_first);
    CHECK(field.record(1, 1).health == 60);
    CHECK(field.record(2, first).damage_to_enemies == 20u);
    CHECK(field.record(2, other).damage_to_enemies == 20u);
    CHECK(field.record(1, 1).damage_received == 40u);
    CHECK(team_turn.shots[0].damage_dealt == 20u);
    CHECK(team_turn.shots[0].resolved == 1);
    CHECK(team_turn.shots[1].damage_dealt == 20u);
    CHECK(team_turn.shots[1].resolved == 1);
    finish_simultaneous_shot_stats(field.state);
    CHECK(field.record(2, first).shots_fired == 1u);
    CHECK(field.record(2, first).shots_missed == 0u);
    CHECK(field.record(2, other).shots_fired == 1u);
    CHECK(field.record(2, other).shots_missed == 0u);
    CHECK(field.record(2, first).most_damage_in_a_turn == 20);
    CHECK(field.record(2, other).most_damage_in_a_turn == 20);

    field.state.objects.remove(field.worm_id(2, first));
    CHECK(field.launch_projectile_for(2, first, weapon, launch_at_shot(2, static_cast<std::int32_t>(first), 20, 20)) ==
          NO_OBJECT);
}

TEST_CASE("real cluster fragments keep all their damage on their own shooter's shot", "[simultaneous turns]") {
    WeaponField field({1, 2});
    field.state.settings.worm_select = WormSelect::CHOSEN;
    field.state.settings.shots_keep_turn = true;
    field.place_worm(1, 1, 20, 20);
    start(field, 1);
    const std::uint32_t first = team_data(field, 2).active_worm;
    REQUIRE(first >= 1);
    REQUIRE(first <= 2);
    const std::uint32_t other = first == 1 ? 2u : 1u;
    open_team_shot(field, 1, 1);
    open_team_shot(field, 2, first);
    tell(field, MessageId::NEXT_WORM, {2});
    open_team_shot(field, 2, other);
    SimultaneousTeamTurn& team_turn = field.state.simultaneous_turns.value().teams[1];
    REQUIRE(team_turn.shots.size() == 2);

    ShotConfig second = plain_blast_shot(20);
    second.cycle_length = 1;
    const WeaponDef cluster = weapon_with_shots(plain_blast_shot(20), second, {1, 0, 2, 100, 0, 90, 0});
    const ObjectId parent =
        field.launch_projectile_for(2, first, cluster, launch_at_shot(2, static_cast<std::int32_t>(first), 20, 20));
    REQUIRE(parent != NO_OBJECT);
    const std::size_t before = field.state.objects.size();
    field.explode_now(parent);
    std::vector<ObjectId> fragments;
    for (auto node = std::next(field.state.objects.begin(), static_cast<std::ptrdiff_t>(before));
         node != field.state.objects.end(); ++node) {
        if (std::holds_alternative<Projectile>(node->kind)) {
            fragments.push_back(node->id);
        }
    }
    REQUIRE(fragments.size() == 2);
    for (const ObjectId fragment : fragments) {
        Projectile& projectile = field.state.objects.get<Projectile>(fragment);
        CHECK(projectile.block.launch.team == 2);
        CHECK(projectile.block.launch.worm == static_cast<std::int32_t>(first));
        CHECK(projectile.block.launch.cycle != 0);
        projectile.entity.block.x = wh::sim::testing::px(20);
        projectile.entity.block.y = wh::sim::testing::px(20);
        field.explode_now(fragment);
    }

    CHECK(field.record(1, 1).health == 40);
    CHECK(field.record(2, first).damage_to_enemies == 60u);
    CHECK(field.record(2, other).damage_to_enemies == 0u);
    CHECK(team_turn.shots[0].damage_dealt == 60u);
    CHECK(team_turn.shots[0].resolved == 1);
    CHECK(team_turn.shots[1].damage_dealt == 0u);
    CHECK(team_turn.shots[1].resolved == 0);
    CHECK(field.state.simultaneous_turns.value().teams[0].shots[0].damage_dealt == 0u);
    finish_simultaneous_shot_stats(field.state);
    CHECK(field.record(2, first).shots_fired == 1u);
    CHECK(field.record(2, first).shots_missed == 0u);
    CHECK(field.record(2, other).shots_fired == 1u);
    CHECK(field.record(2, other).shots_missed == 1u);
}

namespace {

MineSettings simultaneous_mine(std::int32_t strength) {
    return MineSettings{.trigger_radius = 48,
                        .arm_ms = 0,
                        .target_layers = 0x3C,
                        .fuse_ms = 20,
                        .unknown_1 = 0,
                        .unknown_2 = 100,
                        .strength = strength,
                        .unknown_3 = 0};
}

void detonate_mine(MatchState& state, ObjectId mine) {
    Mine& placed = state.objects.get<Mine>(mine);
    placed.block.set_off = 1;
    placed.block.fuse_ms = 20;
}

}  // namespace

TEST_CASE("a dying worm's blast credits its killer and not the victim team", "[simultaneous turns]") {
    BlastScene scene({1, 1, 1});
    scene.place_worm(1, 1, 200, 200);
    scene.place_worm(2, 1, 20, 10);
    scene.place_worm(3, 1, 20, 20);
    start(scene, 1);
    open_team_shot(scene, 1, 1);
    open_team_shot(scene, 2, 1);
    open_team_shot(scene, 3, 1);
    REQUIRE(scene.record(1, 1).damage_to_enemies == 0u);
    REQUIRE(scene.record(2, 1).damage_to_enemies == 0u);

    scene.record(2, 1).health = 0;
    scene.record(2, 1).killer_team = 1;
    scene.record(2, 1).killer_slot = 1;
    scene.record(3, 1).health = 20;
    scene.call(scene.worm_id(2, 1), [&](auto&, MatchDelivery& delivery) { blow_up(scene.worm(2, 1), delivery); });

    CHECK(scene.record(3, 1).health == 0);
    CHECK(scene.record(3, 1).damage_received == 20u);
    CHECK(scene.record(3, 1).killer_team == 1u);
    CHECK(scene.record(3, 1).killer_slot == 1u);
    CHECK(scene.record(1, 1).damage_to_enemies == 20u);
    CHECK(scene.record(1, 1).kills == 1u);
    CHECK(scene.record(2, 1).damage_to_enemies == 0u);
    CHECK(scene.record(2, 1).kills == 0u);
    CHECK(scene.state.data.teams.turn_kills == 1u);
    for (std::uint32_t team = 1; team <= 3; ++team) {
        REQUIRE(scene.state.simultaneous_turns.value().teams[team - 1].shots.size() == 1);
        CHECK(scene.state.simultaneous_turns.value().teams[team - 1].shots[0].damage_dealt == 0u);
        CHECK(scene.state.simultaneous_turns.value().teams[team - 1].shots[0].resolved == 0u);
        CHECK(scene.state.simultaneous_turns.value().teams[team - 1].shots[0].finalized == 0u);
    }
}

TEST_CASE("a map mine's blast records its damage and kill without stealing a shot", "[simultaneous turns]") {
    BlastScene scene;
    scene.place_worm(1, 1, 200, 200);
    scene.place_worm(2, 1, 20, 20);
    scene.open_shot();
    scene.record(2, 1).health = 10;
    const MineLaunch launch{.team = 0,
                            .worm = 0,
                            .x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(10),
                            .speed_x = {},
                            .speed_y = {},
                            .shot = {}};
    const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(50), launch, false, true);
    detonate_mine(scene.state, mine);
    scene.deliver(mine, Message{.id = MessageId::FRAME});
    CHECK(scene.state.objects.at(mine).removed);
    CHECK(scene.record(2, 1).health == 0);
    CHECK(scene.record(2, 1).damage_received == 10u);
    CHECK(scene.record(1, 1).damage_to_enemies == 10u);
    CHECK(scene.record(1, 1).kills == 1u);
    CHECK(scene.state.data.teams.turn_kills == 1u);
    const SimultaneousTeamTurn& team_turn = scene.state.simultaneous_turns.value().teams[0];
    REQUIRE(team_turn.shots.size() == 1);
    CHECK(team_turn.damage_dealt == 0u);
    CHECK(team_turn.kills == 0u);
    CHECK(team_turn.shots[0].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 0);
    CHECK(team_turn.shots[0].finalized == 0);
}

TEST_CASE("a player mine in the current window records its damaging shot", "[simultaneous turns]") {
    BlastScene scene;
    scene.place_worm(1, 1, 200, 200);
    scene.place_worm(2, 1, 20, 20);
    start(scene, 1);
    open_team_shot(scene, 1, 1);
    const MineLaunch launch{.team = 1,
                            .worm = 1,
                            .x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(10),
                            .speed_x = {},
                            .speed_y = {},
                            .shot = {}};
    const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(20), launch, false, true);
    detonate_mine(scene.state, mine);
    scene.deliver(mine, Message{.id = MessageId::FRAME});
    const std::uint32_t damage = scene.record(2, 1).damage_received;
    CHECK(damage > 0u);
    CHECK(scene.record(2, 1).health < 100);
    CHECK(scene.record(1, 1).damage_to_enemies == damage);
    const SimultaneousTeamTurn& team_turn = scene.state.simultaneous_turns.value().teams[0];
    REQUIRE(team_turn.shots.size() == 1);
    CHECK(team_turn.shots[0].damage_dealt == damage);
    CHECK(team_turn.shots[0].resolved == 1);
}

TEST_CASE("a player mine strike credits its launching worm's own shot", "[simultaneous turns]") {
    BlastScene scene({1, 2});
    scene.place_worm(1, 1, 20, 20);
    scene.place_worm(2, 1, 200, 200);
    scene.place_worm(2, 2, 210, 210);
    start(scene, 1);
    open_team_shot(scene, 2, 1);
    open_team_shot(scene, 2, 2);
    const MineLaunch launch{.team = 2,
                            .worm = 2,
                            .x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(10),
                            .speed_x = {},
                            .speed_y = {},
                            .shot = {}};
    const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(20), launch, false, true);
    detonate_mine(scene.state, mine);
    scene.deliver(mine, Message{.id = MessageId::FRAME});
    const std::uint32_t damage = scene.record(1, 1).damage_received;
    REQUIRE(damage > 0u);
    CHECK(scene.record(2, 1).damage_to_enemies == 0u);
    CHECK(scene.record(2, 2).damage_to_enemies == damage);
    const SimultaneousTeamTurn& team_turn = scene.state.simultaneous_turns.value().teams[1];
    REQUIRE(team_turn.shots.size() == 2);
    CHECK(team_turn.shots[0].worm == 1);
    CHECK(team_turn.shots[0].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 0u);
    CHECK(team_turn.shots[1].worm == 2);
    CHECK(team_turn.shots[1].damage_dealt == damage);
    CHECK(team_turn.shots[1].resolved == 1u);
    finish_simultaneous_shot_stats(scene.state);
    CHECK(scene.record(2, 2).shots_fired == 1u);
    CHECK(scene.record(2, 2).shots_missed == 0u);
    CHECK(scene.record(2, 2).most_damage_in_a_turn == static_cast<std::int32_t>(damage));
}

TEST_CASE("a player mine left from an earlier window is an environmental blast", "[simultaneous turns]") {
    BlastScene scene;
    scene.place_worm(1, 1, 200, 200);
    scene.place_worm(2, 1, 20, 20);
    scene.state.data.frame.frame = 5;
    const MineLaunch launch{.team = 1,
                            .worm = 1,
                            .x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(10),
                            .speed_x = {},
                            .speed_y = {},
                            .shot = {}};
    const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(20), launch, false, true);
    scene.state.data.frame.frame = 10;
    start(scene, 1);
    CHECK(scene.state.simultaneous_turns.value().window_start_frame == 10);
    open_team_shot(scene, 1, 1);
    detonate_mine(scene.state, mine);
    scene.deliver(mine, Message{.id = MessageId::FRAME});
    const std::uint32_t damage = scene.record(2, 1).damage_received;
    REQUIRE(damage > 0u);
    CHECK(scene.record(1, 1).damage_to_enemies == damage);
    const SimultaneousTeamTurn& team_turn = scene.state.simultaneous_turns.value().teams[0];
    REQUIRE(team_turn.shots.size() == 1);
    CHECK(team_turn.shots[0].damage_dealt == 0u);
    CHECK(team_turn.shots[0].resolved == 0);
}

TEST_CASE("death blast attribution checks the killer's team and slot bounds", "[simultaneous turns]") {
    for (const auto& [killer_team, killer_slot] :
         {std::pair{std::uint32_t{0}, std::uint32_t{1}}, std::pair{std::uint32_t{7}, std::uint32_t{1}},
          std::pair{std::uint32_t{1}, std::uint32_t{0}}, std::pair{std::uint32_t{1}, std::uint32_t{9}}}) {
        CAPTURE(killer_team, killer_slot);
        BlastScene scene;
        scene.place_worm(1, 1, 200, 200);
        scene.place_worm(2, 1, 400, 400);
        start(scene, 1);
        scene.record(1, 1).killer_team = killer_team;
        scene.record(1, 1).killer_slot = killer_slot;
        scene.call(scene.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { blow_up(scene.worm(1, 1), delivery); });
        CHECK(scene.record(2, 1).damage_received == 0u);
    }
}

TEST_CASE("a mine's player check handles inactive rules and a missing side state", "[simultaneous turns]") {
    // Rules active, but no side state: the mine is an environmental blast.
    {
        BlastScene scene;
        scene.place_worm(1, 1, 200, 200);
        scene.state.simultaneous_turns.reset();
        const MineLaunch launch{.team = 1,
                                .worm = 1,
                                .x = wh::math::Fixed::from_int(20),
                                .y = wh::math::Fixed::from_int(10),
                                .speed_x = {},
                                .speed_y = {},
                                .shot = {}};
        const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(20), launch, false, true);
        detonate_mine(scene.state, mine);
        scene.deliver(mine, Message{.id = MessageId::FRAME});
        CHECK(scene.state.objects.at(mine).removed);
    }

    // Active rules off: the mine is an environmental blast too.
    {
        BlastScene scene;
        scene.state.wormhead_rules = WormheadRules{};
        const MineLaunch launch{.team = 1,
                                .worm = 1,
                                .x = wh::math::Fixed::from_int(20),
                                .y = wh::math::Fixed::from_int(10),
                                .speed_x = {},
                                .speed_y = {},
                                .shot = {}};
        const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(20), launch, false, true);
        detonate_mine(scene.state, mine);
        scene.deliver(mine, Message{.id = MessageId::FRAME});
        CHECK(scene.state.objects.at(mine).removed);
    }
}

TEST_CASE("environmental damage with no source falls back to the manager's last shooter", "[simultaneous turns]") {
    {
        TestMatch match = simultaneous_match({1, 1});
        start(match, 1);
        match.manager().turn.last_team = 2;
        match.manager().turn.last_worm = 1;
        restore_simultaneous_source(match.state, 0, 0, 0, 0, false);
        {
            const AttackBinding binding(match.state, 0, true);
            const AttackScope scope(match.state, 0);
            tell(match, MessageId::HEALTH_LOST, {1, 1, 25, 1});
        }
        CHECK(match.record(1, 1).damage_received == 25u);
        CHECK(match.record(2, 1).damage_to_enemies == 25u);
    }

    {
        TestMatch match = simultaneous_match({1, 1});
        start(match, 1);
        match.manager().turn.last_team = 2;
        match.manager().turn.last_worm = 1;
        SimultaneousTurnState& state = match.state.simultaneous_turns.value();
        state.source_team = 1;
        state.source_worm = 0;
        state.source_shot = 0;
        state.source_environmental = 1;
        tell(match, MessageId::HEALTH_LOST, {1, 1, 10, 1});
        CHECK(match.record(1, 1).damage_received == 10u);
        CHECK(match.record(2, 1).damage_to_enemies == 10u);
    }
}

TEST_CASE("a two-allied-team rope race gives the last rope to the first catch", "[simultaneous turns]") {
    testing::TestWorld scene({1, 1});
    configure_simultaneous(scene, 2);
    scene.set_alliance(2, 0);
    constexpr std::size_t ROPE = static_cast<std::size_t>(Weapon::NINJA_ROPE);
    scene.state.data.teams.inventories[0].counts[ROPE] = 1;
    WeaponDef& weapon = scene.state.setup.weapons[ROPE];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::NINJA_ROPE);
    weapon.options = static_cast<std::int32_t>(1U | (100U << 8));
    scene.place_worm(1, 1, 32, 40);
    scene.place_worm(2, 1, 32, 40);
    scene.solid(0, 10, 64, 11);
    start(scene, 1);
    for (std::uint32_t team = 1; team <= 2; ++team) {
        Worm& worm = scene.worm(team, 1);
        worm.block.weapon = static_cast<std::uint32_t>(ROPE);
        worm.block.active = 1;
        worm.block.has_turn = 1;
        worm.block.shot_limit = 1;
        worm.block.shots = 0;
        worm.entity.block.state = std::to_underlying(WormState::JUMPING);
    }

    scene.events.events.clear();
    const auto throw_for = [&](ObjectId id) {
        scene.call(id, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                throw_rope(object, 0x8000, delivery);
            }
        });
    };
    const auto fly_for = [&](ObjectId id) {
        scene.call(id, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                fly_rope(object, delivery);
            }
        });
    };
    throw_for(scene.worm_id(1, 1));
    throw_for(scene.worm_id(2, 1));
    fly_for(scene.worm_id(1, 1));
    fly_for(scene.worm_id(1, 1));
    CHECK(state_of(scene.worm(1, 1)) == WormState::NINJA_ROPE);
    CHECK(scene.worm(1, 1).block.rope_used == 1);
    CHECK(scene.state.data.teams.inventories[0].counts[ROPE] == 0);
    CHECK(scene.events.told<WeaponUsed>().size() == 1u);

    fly_for(scene.worm_id(2, 1));
    fly_for(scene.worm_id(2, 1));
    CHECK(scene.worm(2, 1).block.rope_flying == 0);
    CHECK(state_of(scene.worm(2, 1)) == WormState::JUMPING);
    CHECK(scene.worm(2, 1).block.rope_used == 0);
    CHECK(scene.worm(2, 1).block.shots == 0);
    CHECK(scene.record(2, 1).use_counts[0] == 0u);
    CHECK(scene.events.told<WeaponUsed>().size() == 1u);
    CHECK(scene.events.told<WeaponPutAway>().size() == 1u);

    // Firing in the air while the shared last rope is gone does not throw.
    scene.call(scene.worm_id(2, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            fire_in_air(object, delivery);
        }
    });
    CHECK(scene.worm(2, 1).block.rope_flying == 0);
    CHECK(state_of(scene.worm(2, 1)) == WormState::JUMPING);
    CHECK(scene.events.told<WeaponUsed>().size() == 1u);
    CHECK(scene.events.told<WeaponPutAway>().size() == 1u);
}

namespace {

std::size_t projectiles_in(const testing::TestMatch& match) {
    std::size_t count = 0;
    for (const auto& node : match.state.objects) {
        if (!node.removed && std::holds_alternative<Projectile>(node.kind)) {
            ++count;
        }
    }

    return count;
}

}  // namespace

TEST_CASE("a repeated weapon's next shot needs a round left after an alliance takes it", "[simultaneous turns]") {
    for (const bool allied_race : {false, true}) {
        CAPTURE(allied_race);
        WeaponField field({1, 2});
        field.set_alliance(2, 0);
        field.state.data.teams.inventories[0].counts[1] = 2;
        WeaponDef& weapon = field.state.setup.weapons[1];
        weapon.aim_style = AimStyle::PLACED;
        weapon.type = std::to_underlying(PlacedType::REPEATED);
        weapon.options = std::to_underlying(PlacingMode::DROPPED);
        weapon.shot_limit = 1;
        weapon.ends_turn = 1;
        weapon.starts_retreat = 1;
        weapon.retreat_time = 3000;
        change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) {
            launch.mode = std::to_underlying(PlacingMode::DROPPED);
            launch.shots.shape = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
            launch.shots.fixed_power_percent = 5;
            launch.shots.first_shot = plain_blast_shot(20);
        });
        field.team(1).block.weapon = Weapon::BAZOOKA;
        field.team(2).block.weapon = Weapon::BAZOOKA;
        start(field, 1);
        Worm& worm = field.worm(1, 1);
        worm.block.weapon = 1;
        worm.block.active = 1;
        worm.block.has_turn = 1;
        worm.block.shot_limit = 1;
        worm.block.shots = 0;
        worm.block.count_setting = 2;
        field.events.events.clear();
        bool dropped = false;
        field.call(field.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                dropped = drop_placed_weapon(object, delivery);
            }
        });
        REQUIRE(dropped);
        CHECK(projectiles_in(field) == 1u);
        CHECK(field.state.data.teams.inventories[0].counts[1] == 1);
        CHECK(worm.block.repeat_count == 2u);
        CHECK(worm.block.repeat_number == 2);
        CHECK(worm.block.shots == 1);
        CHECK(field.state.simultaneous_turns.value().teams[0].reserved_weapon == 1u);
        CHECK(field.events.told<WeaponUsed>().size() == 1u);
        CHECK(field.team(1).block.ammo_owed == 1);

        if (allied_race) {
            tell(field, MessageId::WEAPON_USED, {2, 1, 1, 1, 1, 1, 0, 1});
            CHECK(field.state.data.teams.inventories[0].counts[1] == 0);
        }

        worm.block.repeat_delay_ms = 20;
        field.call(field.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                tick_repeats(object, delivery);
            }
        });

        if (allied_race) {
            CHECK(projectiles_in(field) == 1u);
            CHECK(field.state.data.teams.inventories[0].counts[1] == 0);
            CHECK(state_of(worm) == WormState::IDLE);
            CHECK(worm.block.weapon == 0u);
            CHECK(worm.block.shots == 0);
            CHECK(worm.block.repeat_count == 0u);
            CHECK(worm.block.repeat_number == 0);
            CHECK(field.state.simultaneous_turns.value().teams[0].reserved_weapon == 0);
            CHECK(field.state.simultaneous_turns.value().teams[0].retreat_active == 1);
            CHECK(field.team(1).block.ammo_owed == 0);
            CHECK(field.team(1).block.weapon == Weapon::NONE);
            CHECK(field.events.told<WeaponUsed>().size() == 1u);
            CHECK(field.events.told<WeaponPutAway>().size() == 1u);
        } else {
            CHECK(projectiles_in(field) == 2u);
            CHECK(field.state.data.teams.inventories[0].counts[1] == 0);
            CHECK(worm.block.weapon == 1u);
            CHECK(worm.block.repeat_number == 3);
            CHECK(field.events.told<WeaponUsed>().size() == 2u);
            CHECK(field.events.told<WeaponPutAway>().empty());
        }
    }
}

TEST_CASE("a refused repeat leaves a hanging or jumping worm's motion alone", "[simultaneous turns]") {
    struct Case {
        WormState state;
        Layer layer;
    };

    for (const Case& test :
         {Case{WormState::NINJA_ROPE, Layer::SWINGING_WORMS}, Case{WormState::JUMPING, Layer::JUMPING_WORMS}}) {
        CAPTURE(test.state);
        TestMatch match = simultaneous_match({1});
        match.state.data.teams.inventories[0].counts[weapon_index(Weapon::BAZOOKA)] = 0;
        start(match, 1);
        Worm& worm = match.worm(1, 1);
        worm.block.weapon = 1;
        worm.block.active = 1;
        worm.block.shots = 1;
        worm.block.shot_limit = 1;
        worm.block.repeat_count = 2;
        worm.block.repeat_number = 2;
        worm.block.repeat_delay_ms = 20;
        worm.block.burst_shots = 2;
        worm.block.burst_length = 2;
        worm.block.fall_damage = 77;
        worm.block.rope_used = 1;
        worm.block.rope_flying = 1;
        worm.entity.block.state = std::to_underlying(test.state);
        worm.entity.block.layer = test.layer;
        worm.entity.block.projectile_physics = 1;
        worm.entity.block.collides_with = layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::SWINGING_WORMS);
        match.events.events.clear();
        match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                tick_repeats(object, delivery);
            }
        });
        CHECK(state_of(worm) == test.state);
        CHECK(worm.block.rope_used == 1);
        CHECK(worm.block.rope_flying == 1);
        CHECK(worm.block.fall_damage == 77u);
        CHECK(worm.entity.block.layer == test.layer);
        CHECK(worm.entity.block.projectile_physics == 1);
        CHECK(worm.entity.block.collides_with == (layer_bit(Layer::LANDSCAPE) | layer_bit(Layer::SWINGING_WORMS)));
        CHECK(worm.block.weapon == 0u);
        CHECK(worm.block.shots == 0);
        CHECK(worm.block.repeat_count == 0u);
        CHECK(worm.block.repeat_number == 0);
        CHECK(match.events.told<WeaponPutAway>().size() == 1u);
    }

    // With no shot spent yet, a firing state still returns to idle instead of
    // being left in a weapon-out state.
    TestMatch match = simultaneous_match({1});
    match.state.data.teams.inventories[0].counts[weapon_index(Weapon::BAZOOKA)] = 0;
    start(match, 1);
    Worm& worm = match.worm(1, 1);
    worm.block.weapon = 1;
    worm.block.active = 1;
    worm.block.shots = 0;
    worm.block.repeat_count = 2;
    worm.block.repeat_number = 2;
    worm.block.repeat_delay_ms = 20;
    worm.block.burst_shots = 2;
    worm.block.burst_length = 2;
    worm.entity.block.state = std::to_underlying(WormState::FIRING);
    match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            tick_repeats(object, delivery);
        }
    });
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.shots == 0);
    CHECK(worm.block.repeat_count == 0u);
    CHECK(worm.block.repeat_number == 0);
}

TEST_CASE("a repeated placed weapon's two cows count as one shot when both hit", "[simultaneous turns]") {
    WeaponField field({1, 1});
    field.place_worm(1, 1, 20, 20);
    field.place_worm(2, 1, 60, 20);
    field.state.data.teams.inventories[0].counts[1] = 2;
    WeaponDef& weapon = field.state.setup.weapons[1];
    weapon.aim_style = AimStyle::PLACED;
    weapon.type = std::to_underlying(PlacedType::REPEATED);
    weapon.options = std::to_underlying(PlacingMode::DROPPED);
    weapon.shot_limit = 1;
    weapon.ends_turn = 1;
    weapon.starts_retreat = 1;
    weapon.retreat_time = 3000;
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) {
        launch.mode = std::to_underlying(PlacingMode::DROPPED);
        launch.shots.shape = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
        launch.shots.fixed_power_percent = 5;
        launch.shots.first_shot = plain_blast_shot(20);
    });
    field.team(1).block.weapon = Weapon::BAZOOKA;
    field.team(2).block.weapon = Weapon::BAZOOKA;
    start(field, 1);
    field.record(2, 1).health = 1000;
    Worm& worm = field.worm(1, 1);
    worm.block.weapon = 1;
    worm.block.active = 1;
    worm.block.has_turn = 1;
    worm.block.shot_limit = 1;
    worm.block.shots = 0;
    worm.block.count_setting = 2;
    field.events.events.clear();
    bool dropped = false;
    field.call(field.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            dropped = drop_placed_weapon(object, delivery);
        }
    });
    REQUIRE(dropped);
    worm.block.repeat_delay_ms = 20;
    field.call(field.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            tick_repeats(object, delivery);
        }
    });
    CHECK(field.events.told<WeaponUsed>().size() == 2u);
    const SimultaneousTeamTurn& team_turn = field.state.simultaneous_turns.value().teams[0];
    REQUIRE(team_turn.shots.size() == 1u);

    std::vector<ObjectId> projectiles;
    for (const auto& node : field.state.objects) {
        if (!node.removed && std::holds_alternative<Projectile>(node.kind)) {
            projectiles.push_back(node.id);
        }
    }
    REQUIRE(projectiles.size() == 2u);
    const EntityBlock& victim = field.state.objects.get<Worm>(field.worm_id(2, 1)).entity.block;
    std::uint32_t previous_damage = 0;
    for (const ObjectId id : projectiles) {
        Projectile& projectile = field.state.objects.get<Projectile>(id);
        projectile.entity.block.x = victim.x;
        projectile.entity.block.y = victim.y;
        field.explode_now(id);
        const std::uint32_t damage_so_far = field.record(1, 1).damage_to_enemies;
        CHECK(damage_so_far > previous_damage);
        previous_damage = damage_so_far;
    }
    const std::uint32_t damage = previous_damage;
    REQUIRE(damage > 0u);
    CHECK(field.record(2, 1).damage_received > 0u);
    CHECK(field.record(1, 1).damage_to_enemies == damage);
    const std::uint32_t shot_damage = team_turn.shots[0].damage_dealt;
    CHECK(shot_damage >= damage);
    CHECK(team_turn.shots[0].resolved == 1);
    finish_simultaneous_shot_stats(field.state);
    CHECK(field.record(1, 1).shots_fired == 1u);
    CHECK(field.record(1, 1).shots_missed == 0u);
    CHECK(field.record(1, 1).most_damage_in_a_turn == static_cast<std::int32_t>(shot_damage));
}

TEST_CASE("a burst weapon's later pellets do not add simultaneous shots", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    match.state.setup.weapons[1].shot_limit = 1;
    start(match, 1);
    for (std::int32_t burst = 1; burst <= 3; ++burst) {
        tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, burst, 3, 0, 1});
        tell(match, MessageId::HEALTH_LOST, {2, 1, burst * 10, 1});
    }
    const SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[0];
    REQUIRE(team_turn.shots.size() == 1u);
    CHECK(team_turn.shots[0].damage_dealt == 60u);
    CHECK(team_turn.shots[0].resolved == 1);
    finish_simultaneous_shot_stats(match.state);
    CHECK(match.record(1, 1).shots_fired == 1u);
    CHECK(match.record(1, 1).shots_missed == 0u);
    CHECK(match.record(1, 1).damage_to_enemies == 60u);
    CHECK(match.record(1, 1).most_damage_in_a_turn == 60);
}

TEST_CASE("a two-shot weapon adds a shot for its second pull only when shots keep the turn", "[simultaneous turns]") {
    for (const bool keep : {false, true}) {
        CAPTURE(keep);
        TestMatch match = simultaneous_match({1});
        match.state.settings.shots_keep_turn = keep;
        WeaponDef& weapon = match.state.setup.weapons[1];
        weapon.ends_turn = 1;
        weapon.starts_retreat = 0;
        weapon.shot_limit = 2;
        start(match, 1);
        tell(match, MessageId::WEAPON_USED, {1, 1, 1, 2, 1, 1, 0, 1});
        tell(match, MessageId::WEAPON_USED, {1, 1, 2, 2, 1, 1, 0, 1});
        const SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[0];
        CHECK(team_turn.shots.size() == (keep ? 2u : 1u));
    }
}

TEST_CASE("clearing the simultaneous source handles inactive rules and missing state", "[simultaneous turns]") {
    TestMatch inactive({1});
    clear_simultaneous_source(inactive.state);
    CHECK_FALSE(inactive.state.simultaneous_turns.has_value());

    TestMatch missing = simultaneous_match({1});
    missing.state.simultaneous_turns.reset();
    clear_simultaneous_source(missing.state);
    CHECK_FALSE(missing.state.simultaneous_turns.has_value());

    TestMatch active = simultaneous_match({1});
    start(active, 1);
    SimultaneousTurnState& state = active.state.simultaneous_turns.value();
    state.source_team = 1;
    state.source_worm = 1;
    state.source_shot = 1;
    state.source_environmental = 1;
    state.source_depth = 2;
    clear_simultaneous_source(active.state);
    CHECK(state.source_team == 0u);
    CHECK(state.source_worm == 0u);
    CHECK(state.source_shot == 0u);
    CHECK(state.source_environmental == 0u);
    CHECK(state.source_depth == 2u);
}

namespace {

// Ends both teams' turns in a simultaneous window with team 1's shot still
// the selected source, leaving the settled window between turns.
void end_window_with_source(TestMatch& match) {
    SimultaneousTurnState& state = match.state.simultaneous_turns.value();
    for (SimultaneousTeamTurn& team : state.teams) {
        team.shot_ended_turn = 1;
    }

    tell(match, MessageId::END_TURN, {1});
    tell(match, MessageId::END_TURN, {2});
    LineQueue& lines = match.state.transient.lines;
    lines.head = 0;
    lines.tail = 0;
    lines.state = LineState::NONE;
    lines.hold_ms = 0;
    match.state.data.frame.physics_countdown = 0;
    match.state.transient.lose_control_timer = 0;
}

}  // namespace

TEST_CASE("post-window poison does not credit the window's last shooter", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    REQUIRE(match.state.simultaneous_turns.value().source_team == 1u);
    end_window_with_source(match);
    REQUIRE(match.state.simultaneous_turns.value().source_team == 1u);

    ManagerTurnBlock& turn = match.manager().turn;
    turn.poison_pending = 1;
    match.worm(2, 1).block.poison = 10;
    update(match);

    CHECK(match.state.simultaneous_turns.value().source_team == 0u);
    CHECK(match.state.simultaneous_turns.value().source_worm == 0u);
    CHECK(match.record(2, 1).health == 90);
    CHECK(match.record(2, 1).damage_received == 0u);
    CHECK(match.record(1, 1).damage_to_enemies == 0u);
    CHECK(match.record(1, 1).kills == 0u);
    CHECK(match.state.data.teams.teams[0].previous_alliance_group == 0);
    CHECK(match.state.data.teams.turn_kills == 0u);
    CHECK(turn.damage_dealt == 0u);
    CHECK(turn.kills == 0u);
}

TEST_CASE("post-window water rise and health drop do not credit the last shooter", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    tell(match, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, 1});
    end_window_with_source(match);
    REQUIRE(match.state.simultaneous_turns.value().source_team == 1u);

    Settings& settings = match.state.settings;
    settings.water_rise_per_turn = 10;
    settings.sudden_death_health_drop = 30;
    settings.sudden_death_ends_round = false;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.water_rise_pending = 1;
    update(match);

    CHECK(match.state.simultaneous_turns.value().source_team == 0u);
    CHECK(match.manager().frame.water_rise_seconds == 1);
    CHECK(match.record(1, 1).health == 70);
    CHECK(match.record(2, 1).health == 70);
    CHECK(match.record(1, 1).damage_received == 0u);
    CHECK(match.record(2, 1).damage_received == 0u);
    CHECK(match.record(1, 1).damage_to_enemies == 0u);
    CHECK(match.state.data.teams.teams[0].previous_alliance_group == 0);
    CHECK(match.state.data.teams.turn_kills == 0u);
    CHECK(turn.damage_dealt == 0u);
    CHECK(turn.kills == 0u);

    // A worm the raised water then drowns records no damage against the
    // window's former shooter either.
    Worm& victim = match.worm(2, 1);
    victim.entity.block.drowned = 1;
    match.deliver(match.worm_id(2, 1), Message{.id = MessageId::FRAME});
    CHECK(match.record(2, 1).health == 0);
    CHECK(match.record(2, 1).damage_received == 0u);
    CHECK(match.record(1, 1).damage_to_enemies == 0u);
    CHECK(match.record(1, 1).kills == 0u);
    CHECK(match.state.data.teams.teams[0].previous_alliance_group == 0);
    CHECK(match.state.data.teams.turn_kills == 0u);
    CHECK(turn.damage_dealt == 0u);
    CHECK(turn.kills == 0u);
}

TEST_CASE("a crate sheep's teamless explosion records damage and kills without stealing a shot",
          "[simultaneous turns]") {
    BlastScene scene;
    scene.open_shot();
    scene.place_worm(2, 1, 60, 20);
    ShuffleBag& bag = scene.state.data.random.bags[2];
    bag.remaining = 1;
    bag.entries[0] = 0;
    ShotSet sheep{};
    sheep.shape = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
    sheep.first_shot = plain_blast_shot(20);
    scene.state.setup.sheep_copy = std::bit_cast<decltype(scene.state.setup.sheep_copy)>(sheep);
    scene.state.setup.map_width = 640;
    scene.state.setup.map_height = 480;
    CrateContents contents{};
    contents.kind = CrateKind::WEAPON;
    contents.weapon = Weapon::SHEEP;
    contents.drop_x = wh::math::Fixed::from_int(500);
    contents.drop_y = wh::math::Fixed::from_int(400);
    ObjectId crate = NO_OBJECT;
    scene.call(scene.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            crate = spawn_crate(delivery, contents, CrateEntry::PARACHUTE);
        }
    });
    REQUIRE(crate != NO_OBJECT);
    scene.deliver(crate, Message{.id = MessageId::BLOW_UP_CRATE});
    scene.deliver(crate, Message{.id = MessageId::FRAME});
    CHECK(scene.state.objects.at(crate).removed);

    ObjectId sheep_id = NO_OBJECT;
    for (const auto& node : scene.state.objects) {
        if (node.removed) {
            continue;
        }

        if (const auto* projectile = std::get_if<Projectile>(&node.kind);
            projectile != nullptr && projectile->block.launch.team == 0) {
            sheep_id = node.id;
        }
    }

    REQUIRE(sheep_id != NO_OBJECT);
    scene.record(2, 1).health = 15;
    Projectile& projectile = scene.state.objects.get<Projectile>(sheep_id);
    const EntityBlock& victim = scene.state.objects.get<Worm>(scene.worm_id(2, 1)).entity.block;
    projectile.entity.block.x = victim.x;
    projectile.entity.block.y = victim.y;
    projectile.entity.block.speed_x = {};
    projectile.entity.block.speed_y = {};
    projectile.block.fuse_left_ms = 0;
    projectile.block.delay_left = 0;
    scene.deliver(sheep_id, Message{.id = MessageId::FRAME});

    CHECK(scene.state.objects.at(sheep_id).removed);
    CHECK(scene.record(2, 1).health == 0);
    CHECK(scene.record(2, 1).damage_received == 15u);
    CHECK(scene.record(1, 1).damage_to_enemies == 15u);
    CHECK(scene.record(1, 1).kills == 1u);
    CHECK(scene.state.data.teams.turn_kills == 1u);
    scene.check_unstolen();
}

TEST_CASE("a teamless fire burn records damage and a kill without stealing a shot", "[simultaneous turns]") {
    BlastScene scene;
    scene.place_worm(1, 1, 200, 200);
    scene.open_shot();
    scene.place_worm(2, 1, 20, 20);
    scene.record(2, 1).health = 5;
    const FireLaunch launch{.x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(20),
                            .speed_x = {},
                            .speed_y = {},
                            .spread_way = 0,
                            .unknown_1 = 0,
                            .damage = 7,
                            .lifetime_ms = 5000,
                            .spread_ms = 100,
                            .generations = 0,
                            .lasting = 0,
                            .team = 0};
    const ObjectId fire = construct_fire(scene.state, launch);
    REQUIRE(fire != NO_OBJECT);
    scene.state.data.frame.frame = 1;
    scene.deliver(fire, Message{.id = MessageId::FRAME});

    CHECK(scene.record(2, 1).health == 0);
    CHECK(scene.record(2, 1).damage_received == 5u);
    CHECK(scene.record(1, 1).damage_to_enemies == 5u);
    CHECK(scene.record(1, 1).kills == 1u);
    CHECK(scene.state.data.teams.turn_kills == 1u);
    scene.check_unstolen();
}

TEST_CASE("an unavailable in-place shot queues no sound or animation", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1});
    match.state.data.teams.inventories[0].counts[weapon_index(Weapon::BAZOOKA)] = 0;
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::DRAGON_BALL);
    start(match, 1);
    Worm& worm = match.worm(1, 1);
    worm.block.weapon = 1;
    worm.block.active = 1;
    worm.block.shot_limit = 1;
    worm.block.shots = 0;
    worm.block.burst_shots = 1;
    worm.block.burst_length = 1;
    worm.entity.block.state = std::to_underlying(WormState::JUMPING);
    worm.animation = {};
    worm.animation.glyph = 7;
    match.events.events.clear();
    match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            use_in_place_in_flight(object, delivery);
        }
    });
    CHECK(worm.block.shots == 0);
    CHECK(worm.block.weapon == 1u);
    CHECK(state_of(worm) == WormState::JUMPING);
    CHECK(worm.animation.glyph == 7);
    CHECK(worm.animation.queue[0].glyph == 0);
    CHECK(match.events.told<SoundQueued>().empty());
}

TEST_CASE("queued reactions drain from every killing team's shooter in a simultaneous window", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1, 1});
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.setup.weapons[1].starts_retreat = 0;
    start(match, 1);
    const auto say_queued = [&] {
        bool said = false;
        match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                said = say_queued_reaction(object, delivery);
            }
        });
        return said;
    };

    // A non-holder team's kill is queued on its own worm and said at the
    // window's end even while the holder's shown worm has none.
    match.state.data.teams.inventories[1].counts[1] = 1;
    tell(match, MessageId::WEAPON_USED, {2, 1, 1, 1, 1, 1, 0, 1});
    match.record(3, 1).health = 0;
    tell(match, MessageId::HEALTH_LOST, {3, 1, 100, 1});
    CHECK(match.record(2, 1).queued_reactions == 1u);
    match.manager().turn.last_team = 1;
    match.manager().turn.last_worm = 1;
    CHECK(say_queued());
    CHECK(match.record(2, 1).queued_reactions == 0u);
    CHECK(match.record(1, 1).queued_reactions == 0u);

    // Every bound of the holder's shown worm falls through to the scan.
    for (const auto& [team, worm] : {std::pair{0u, 0u}, std::pair{7u, 1u}, std::pair{1u, 0u}, std::pair{1u, 9u}}) {
        CAPTURE(team, worm);
        match.record(2, 1).queued_reactions = 1;
        match.manager().turn.last_team = team;
        match.manager().turn.last_worm = worm;
        CHECK(say_queued());
        CHECK(match.record(2, 1).queued_reactions == 0u);
    }

    // The holder's shown worm is said first, then another team's.
    match.record(1, 1).queued_reactions = 1;
    match.record(2, 1).queued_reactions = 2;
    match.manager().turn.last_team = 1;
    match.manager().turn.last_worm = 1;
    CHECK(say_queued());
    CHECK(match.record(1, 1).queued_reactions == 0u);
    CHECK(match.record(2, 1).queued_reactions == 2u);
    CHECK(say_queued());
    CHECK(match.record(2, 1).queued_reactions == 0u);
    CHECK_FALSE(say_queued());
}

TEST_CASE("a Suicide Bomber's self-kill credits its own shot and leaves another team's shot alone",
          "[simultaneous turns]") {
    BlastScene scene;
    WeaponDef& bomber = scene.state.setup.weapons[weapon_index(Weapon::SUICIDE_BOMBER)];
    bomber.aim_style = AimStyle::IN_PLACE;
    bomber.type = std::to_underlying(InPlaceType::SUICIDE_BOMBER);
    bomber.shot_limit = 1;
    bomber.ends_turn = 1;
    bomber.starts_retreat = 0;
    bomber.options = 7;
    bomber.parameter = 30;
    scene.state.data.teams.inventories[0].counts[weapon_index(Weapon::SUICIDE_BOMBER)] = 1;
    scene.place_worm(1, 1, 20, 20);
    scene.place_worm(2, 1, 200, 200);
    start(scene, 1);

    Worm& bomber_worm = scene.worm(1, 1);
    bomber_worm.block.weapon = static_cast<std::uint32_t>(Weapon::SUICIDE_BOMBER);
    bomber_worm.entity.block.state = std::to_underlying(WormState::SUICIDE_BOMBER);
    bomber_worm.animation.value = 0x10000;
    scene.record(1, 1).health = 40;
    tell(scene, MessageId::WEAPON_USED, {1, 1, 1, 1, 1, 1, 0, static_cast<std::int32_t>(Weapon::SUICIDE_BOMBER)});
    REQUIRE(scene.state.simultaneous_turns.value().teams[0].shots.size() == 1u);

    open_team_shot(scene, 2, 1);
    const SimultaneousTurnState& state = scene.state.simultaneous_turns.value();
    REQUIRE(state.source_team == 2u);
    REQUIRE(state.source_worm == 1u);
    REQUIRE(state.source_shot == 1u);
    REQUIRE(state.teams[1].shots.size() == 1u);

    scene.call(scene.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            CHECK(tick_suicide_bomber(object, delivery));
        }
    });

    CHECK(scene.state.objects.at(scene.worm_id(1, 1)).removed);
    CHECK(scene.record(1, 1).health == 0);
    CHECK(scene.record(1, 1).damage_received == 40u);
    CHECK(scene.record(1, 1).damage_to_enemies == 0u);
    CHECK(scene.record(1, 1).damage_to_allies == 40u);
    CHECK(scene.record(1, 1).allies_killed == 1u);
    CHECK(scene.record(1, 1).kills == 0u);
    CHECK(scene.record(2, 1).damage_to_enemies == 0u);
    CHECK(scene.record(2, 1).kills == 0u);
    CHECK(scene.record(2, 1).queued_reactions == 0u);
    CHECK(scene.manager().turn.self_kill_team == 1u);
    CHECK(scene.manager().turn.kills == 1u);
    CHECK(scene.manager().turn.damage_dealt == 40u);

    const SimultaneousTeamTurn& first_turn = state.teams[0];
    const SimultaneousTeamTurn& second_turn = state.teams[1];
    REQUIRE(first_turn.shots.size() == 1);
    CHECK(first_turn.shots[0].damage_dealt == 40u);
    CHECK(first_turn.shots[0].kills == 1u);
    CHECK(first_turn.shots[0].resolved == 1);
    REQUIRE(second_turn.shots.size() == 1);
    CHECK(second_turn.shots[0].damage_dealt == 0u);
    CHECK(second_turn.shots[0].resolved == 0);
    CHECK(state.source_team == 2u);
    CHECK(state.source_worm == 1u);
    CHECK(state.source_shot == 1u);
    CHECK(state.source_environmental == 0u);
    CHECK(state.source_depth == 0u);

    finish_simultaneous_shot_stats(scene.state);
    CHECK(scene.record(1, 1).shots_fired == 1u);
    CHECK(scene.record(1, 1).shots_missed == 0u);
    CHECK(scene.record(1, 1).most_damage_in_a_turn == 40);
    CHECK(scene.record(2, 1).shots_fired == 1u);
    CHECK(scene.record(2, 1).shots_missed == 1u);
}

TEST_CASE("manual placement keeps placement-turn falling and drowning damage accounting", "[simultaneous turns]") {
    {
        TestMatch match = simultaneous_match({1, 1});
        enable_simultaneous_turns(match.state);
        match.manager().turn.cursors.placing_worms = 1;
        start(match, 1);
        REQUIRE(match.state.simultaneous_turns.has_value());
        CHECK(match.state.simultaneous_turns.value().source_team == 0u);
        CHECK(match.manager().turn.last_team == 1u);
        CHECK(match.manager().turn.last_worm == 1u);

        match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                spend_health(object, 10, false, 1, delivery);
            }
        });
        CHECK(match.record(1, 1).health == 90);
        CHECK(match.record(1, 1).damage_received == 10u);
        CHECK(match.record(1, 1).damage_to_allies == 10u);
        CHECK(match.state.data.teams.teams[0].previous_alliance_group == 10);
        CHECK(match.manager().turn.damage_dealt == 10u);
        CHECK(match.state.simultaneous_turns.value().source_team == 0u);
    }

    {
        TestMatch match = simultaneous_match({1, 1});
        enable_simultaneous_turns(match.state);
        match.manager().turn.cursors.placing_worms = 1;
        start(match, 1);
        CHECK(match.state.simultaneous_turns.value().source_team == 0u);
        match.worm(1, 1).entity.block.drowned = 1;
        match.deliver(match.worm_id(1, 1), Message{.id = MessageId::FRAME});
        CHECK(match.record(1, 1).health == 0);
        CHECK(match.record(1, 1).damage_received == 100u);
        CHECK(match.record(1, 1).damage_to_allies == 100u);
        CHECK(match.record(1, 1).allies_killed == 1u);
        CHECK(match.state.data.teams.teams[0].previous_alliance_group == 100);
        CHECK(match.manager().turn.damage_dealt == 100u);
        CHECK(match.manager().turn.kills == 1u);
        CHECK(match.manager().turn.self_kill_team == 1u);
    }
}

TEST_CASE("a simultaneous self-kill reaction speech follows the killing team's shot end", "[simultaneous turns]") {
    const auto react = [](TestMatch& match) {
        bool said = false;
        match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                said = react_to_turn(object, delivery);
            }
        });
        return said;
    };

    for (const bool ended : {false, true}) {
        CAPTURE(ended);
        TestMatch match = simultaneous_match({2, 1});
        match.state.setup.weapons[1].ends_turn = 1;
        match.state.setup.weapons[1].starts_retreat = 0;
        start(match, 1);
        tell(match, MessageId::WEAPON_USED, {1, 2, 1, 1, 1, 1, 0, 1});
        SimultaneousTeamTurn& team_turn = match.state.simultaneous_turns.value().teams[0];
        REQUIRE(team_turn.shot_ended_turn == 1u);
        team_turn.shot_ended_turn = ended ? 1u : 0u;
        match.record(1, 2).health = 0;
        tell(match, MessageId::HEALTH_LOST, {1, 2, 100, 1});
        ManagerTurnBlock& turn = match.manager().turn;
        CHECK(turn.self_kill_team == 1u);
        CHECK(turn.shot_ended_turn == 0u);
        match.events.events.clear();
        CHECK(react(match));
        CHECK(turn.self_kill_team == 0u);
        const auto queued = match.events.told<SoundQueued>();
        CHECK(queued.size() == (ended ? 1u : 0u));
        if (ended) {
            const auto* speech = std::get_if<wh::ids::SpeechLine>(&queued[0].sound);
            REQUIRE(speech != nullptr);
            CHECK((speech->line == wh::ids::SpeechCategory::STUPID ||
                   speech->line == wh::ids::SpeechCategory::OI_NUTTER ||
                   speech->line == wh::ids::SpeechCategory::BUMMER));
        }
    }

    // An out-of-range self-kill team is cleared without reading a record.
    TestMatch invalid = simultaneous_match({2, 1});
    start(invalid, 1);
    invalid.manager().turn.self_kill_team = 7;
    invalid.events.events.clear();
    CHECK(react(invalid));
    CHECK(invalid.manager().turn.self_kill_team == 0u);
    CHECK(invalid.events.told<SoundQueued>().empty());

    // Active rules without side state fall back to the manager's shot mark.
    TestMatch no_state = simultaneous_match({2, 1});
    start(no_state, 1);
    no_state.state.simultaneous_turns.reset();
    no_state.manager().turn.self_kill_team = 1;
    no_state.manager().turn.shot_ended_turn = 1;
    no_state.events.events.clear();
    CHECK(react(no_state));
    CHECK(no_state.events.told<SoundQueued>().size() == 1u);
}

TEST_CASE("a mid-air rope re-shoot attaches on a team's last rope", "[simultaneous turns]") {
    testing::TestWorld scene({1, 1});
    configure_simultaneous(scene, 2);
    scene.state.settings.super_weapons = SuperWeapons::ON;
    constexpr std::size_t ROPE = static_cast<std::size_t>(Weapon::NINJA_ROPE);
    scene.state.data.teams.inventories[0].counts[ROPE] = 1;
    WeaponDef& weapon = scene.state.setup.weapons[ROPE];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::NINJA_ROPE);
    weapon.options = static_cast<std::int32_t>(1U | (100U << 8));
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    scene.place_worm(1, 1, 32, 40);
    scene.place_worm(2, 1, 200, 200);
    scene.solid(0, 10, 64, 11);
    start(scene, 1);

    Worm& worm = scene.worm(1, 1);
    worm.block.weapon = static_cast<std::uint32_t>(ROPE);
    worm.block.active = 1;
    worm.block.has_turn = 1;
    worm.block.shot_limit = 1;
    worm.block.shots = 0;
    worm.block.facing = 1;
    worm.block.aim_angle = 0x10000;
    worm.entity.block.state = std::to_underlying(WormState::JUMPING);
    scene.events.events.clear();
    const auto run_worm = [&](auto action) {
        scene.call(scene.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                action(object, delivery);
            }
        });
    };
    run_worm([](Worm& actor, MatchDelivery& delivery) { throw_rope(actor, 0x8000, delivery); });
    run_worm([](Worm& actor, MatchDelivery& delivery) { fly_rope(actor, delivery); });
    run_worm([](Worm& actor, MatchDelivery& delivery) { fly_rope(actor, delivery); });
    REQUIRE(state_of(worm) == WormState::NINJA_ROPE);
    CHECK(worm.block.rope_used == 1);
    CHECK(worm.block.ropes_left == 1);
    CHECK(scene.state.data.teams.inventories[0].counts[ROPE] == 0);
    CHECK(scene.state.simultaneous_turns.value().teams[0].reserved_weapon == 0);
    CHECK(scene.events.told<WeaponUsed>().size() == 1u);
    CHECK(scene.events.told<WeaponPutAway>().size() == 1u);
    CHECK(scene.record(1, 1).use_counts[0] == 1u);

    run_worm([&](Worm& actor, MatchDelivery& delivery) { set_state(actor, WormState::JUMPING, delivery); });
    CHECK(state_of(worm) == WormState::JUMPING);
    CHECK(worm.block.rope_used == 1);
    worm.block.weapon = static_cast<std::uint32_t>(ROPE);
    worm.block.active = 1;
    run_worm([](Worm& actor, MatchDelivery& delivery) { fire_in_air(actor, delivery); });
    CHECK(worm.block.rope_flying == 1);
    run_worm([](Worm& actor, MatchDelivery& delivery) { fly_rope(actor, delivery); });
    run_worm([](Worm& actor, MatchDelivery& delivery) { fly_rope(actor, delivery); });

    CHECK(state_of(worm) == WormState::NINJA_ROPE);
    CHECK(worm.block.rope_flying == 0);
    CHECK(worm.block.rope_used == 1);
    CHECK(worm.block.ropes_left == 0);
    CHECK(scene.state.data.teams.inventories[0].counts[ROPE] == 0);
    CHECK(scene.state.simultaneous_turns.value().teams[0].reserved_weapon == 0);
    CHECK(scene.state.simultaneous_turns.value().teams[0].shots.empty());
    CHECK(scene.events.told<WeaponUsed>().size() == 1u);
    CHECK(scene.events.told<WeaponPutAway>().size() == 1u);
    CHECK(scene.record(1, 1).use_counts[0] == 2u);
}

TEST_CASE("manual placement self-kill reaction speech uses the manager's shot mark", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({2, 1});
    enable_simultaneous_turns(match.state);
    match.manager().turn.cursors.placing_worms = 1;
    start(match, 1);
    REQUIRE(match.state.simultaneous_turns.has_value());
    CHECK(match.state.simultaneous_turns.value().teams[0].shot_ended_turn == 0);

    ManagerTurnBlock& turn = match.manager().turn;
    turn.self_kill_team = 1;
    turn.shot_ended_turn = 1;
    match.events.events.clear();
    bool said = false;
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            said = react_to_turn(object, delivery);
        }
    });
    CHECK(said);
    CHECK(turn.self_kill_team == 0u);
    const auto queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1u);
    const auto* speech = std::get_if<wh::ids::SpeechLine>(&queued[0].sound);
    REQUIRE(speech != nullptr);
    CHECK((speech->line == wh::ids::SpeechCategory::STUPID || speech->line == wh::ids::SpeechCategory::OI_NUTTER ||
           speech->line == wh::ids::SpeechCategory::BUMMER));
}

TEST_CASE("each turn mode's policy answers with its own three parts", "[simultaneous turns]") {
    TestMatch wa({1, 1});
    CHECK(&turn_policy(wa.state) == &sequential_policy());

    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    REQUIRE(simultaneous_turn(match.state));
    CHECK(&turn_policy(match.state) == &simultaneous_policy());
    ManagerTurnBlock& turn = match.manager().turn;
    REQUIRE(turn.team == 1u);

    // A team's turn state: the manager's one retreat mark is the turn's team's
    // in WA's turns and no team's in the window.
    turn.retreat_active = 1;
    CHECK(sequential_policy().teams().retreat_runs(match.state, turn, 1));
    CHECK_FALSE(simultaneous_policy().teams().retreat_runs(match.state, turn, 1));
    turn.retreat_active = 0;

    // The shots' books: a rope thrown again is a new shot only in WA's turns.
    CHECK(sequential_policy().shots().rope_rethrow_starts_new_shot(match.state));
    CHECK_FALSE(simultaneous_policy().shots().rope_rethrow_starts_new_shot(match.state));

    // The turn's course: in WA's turns only the turn's team has a turn to
    // surrender, in the window every team in it has.
    CHECK_FALSE(sequential_policy().flow().surrender_has_turn(match.state, turn, 2));
    CHECK(simultaneous_policy().flow().surrender_has_turn(match.state, turn, 2));

    // Only the window's side state is part of the match's checksum.
    REQUIRE(simultaneous_checksum(match.state) != 0u);
    CHECK(sequential_policy().state_checksum(match.state) == 0u);
    CHECK(simultaneous_policy().state_checksum(match.state) == simultaneous_checksum(match.state));
}

TEST_CASE("turn policy fallbacks outside a simultaneous window stay WA's", "[simultaneous turns]") {
    TestMatch sequential({1, 1});
    const TeamTurnPolicy& wa = turn_policy(sequential.state).teams();
    wa.set_worm_choice(sequential.state, 1, true);
    CHECK(sequential.state.data.frame.worm_select == 1u);
    wa.set_worm_choice(sequential.state, 1, false);
    CHECK(sequential.state.data.frame.worm_select == 0u);
    {
        const AttackBinding binding(sequential.state, 1);
        const AttackScope scope(sequential.state, 1);
        CHECK_FALSE(sequential.state.simultaneous_turns.has_value());
    }

    TestMatch no_side = simultaneous_match({1});
    no_side.state.simultaneous_turns.reset();
    {
        const AttackScope scope(no_side.state, 1);
    }

    TestMatch quiet = simultaneous_match({1, 1});
    start(quiet, 1);
    end_window(quiet);
    REQUIRE(quiet.state.simultaneous_turns.has_value());
    CHECK_FALSE(simultaneous_turn(quiet.state));
    const TurnPolicy& policy = turn_policy(quiet.state);
    ManagerTurnBlock& turn = quiet.manager().turn;

    CHECK_FALSE(policy.teams().may_choose_worm(quiet.state, 1));
    policy.teams().set_worm_choice(quiet.state, 1, true);
    CHECK(quiet.state.data.frame.worm_select == 1u);
    turn.team = 1;
    turn.worm = 1;
    turn.turn_time_left_ms = 10000;
    turn.retreat_time_ms = 7;
    CHECK(&policy.teams().retreat_time_ms(quiet.state, turn, 1) == &turn.retreat_time_ms);
    CHECK_FALSE(policy.teams().retreat_runs(quiet.state, turn, 1));
    turn.retreat_active = 1;
    CHECK(policy.teams().retreat_runs(quiet.state, turn, 1));
    turn.retreat_active = 0;
    policy.flow().crate_shower_started(quiet.state, 1);
    CHECK_FALSE(policy.teams().blocks_weapon_select(quiet.state, turn, 1));

    tell(quiet, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 1, 0, 1});
    tell(quiet, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    team_data(quiet, 1).active_worm = 1;
    tell(quiet, MessageId::NEXT_WORM, {1});

    turn.team = 1;
    turn.worm = 1;
    tell(quiet, MessageId::END_TURN, {1});
    CHECK(turn.team == 0u);

    turn.team = 1;
    turn.worm = 1;
    quiet.call(quiet.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            end_turn(object, delivery);
        }
    });
    CHECK(turn.team == 0u);

    turn.team = 1;
    tell(quiet, MessageId::SURRENDER, {1});
    CHECK(quiet.state.data.teams.teams[0].eliminated != 0);

    start_window(sequential);
    CHECK(simultaneous_shot_available(sequential.state, 1, wh::ids::Weapon::BAZOOKA));
}

TEST_CASE("a team's retreat in a simultaneous window is the team's own", "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    start(match, 1);
    REQUIRE(simultaneous_turn(match.state));
    const TeamTurnPolicy& policy = turn_policy(match.state).teams();
    ManagerTurnBlock& turn = match.manager().turn;

    // The manager's one retreat mark is no team's while the window is open.
    turn.retreat_active = 1;
    CHECK_FALSE(policy.retreat_runs(match.state, turn, 1));
    CHECK_FALSE(policy.retreat_runs(match.state, turn, 2));
    turn.retreat_active = 0;

    SimultaneousTurnState& window = match.state.simultaneous_turns.value();
    window.teams[1].retreat_active = 1;
    CHECK_FALSE(policy.retreat_runs(match.state, turn, 1));
    CHECK(policy.retreat_runs(match.state, turn, 2));

    // No team past the six has one, nor a team that is out of the window.
    CHECK_FALSE(policy.retreat_runs(match.state, turn, 0));
    CHECK_FALSE(policy.retreat_runs(match.state, turn, 7));
    window.playing = 0x01;
    CHECK_FALSE(policy.retreat_runs(match.state, turn, 2));
}

TEST_CASE("Immediate waits for a triggered mine before deciding the round", "[simultaneous turns]") {
    BlastScene scene;
    scene.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    scene.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    scene.place_worm(1, 1, 200, 200);
    scene.open_shot();
    scene.record(1, 1).health = 0;
    scene.record(1, 1).control_state = WormState::DEAD;
    scene.record(2, 1).health = 10;
    tell(scene, MessageId::END_TURN, {1});
    tell(scene, MessageId::END_TURN, {2});
    const auto& turn = scene.manager().turn;
    REQUIRE(turn.team == 0u);
    REQUIRE(standing_alliances(scene.state) == 1);

    const MineLaunch launch{.team = 0,
                            .worm = 0,
                            .x = wh::math::Fixed::from_int(20),
                            .y = wh::math::Fixed::from_int(10),
                            .speed_x = {},
                            .speed_y = {},
                            .shot = {}};
    const ObjectId mine = construct_mine(scene.state, scene.root, simultaneous_mine(50), launch, false, true);
    auto& mine_block = scene.state.objects.get<Mine>(mine).block;
    mine_block.set_off = 1;
    mine_block.fuse_ms = 80;
    for (int step = 0; step < 3; ++step) {
        scene.deliver(mine, Message{.id = MessageId::FRAME});
        update(scene);
        CHECK(turn.standing_cursor == 0u);
        CHECK(turn.round_over == 0u);
        CHECK(mine_block.set_off != 0);
    }

    scene.deliver(mine, Message{.id = MessageId::FRAME});
    CHECK(scene.state.objects.at(mine).removed);
    CHECK(scene.record(2, 1).health == 0);
    CHECK(standing_alliances(scene.state) == 0);
}

TEST_CASE("sequential IMMEDIATE starts the next turn while physics and busy projectiles continue",
          "[simultaneous turns]") {
    const auto make_match = [](WormheadTurnEndPolicy policy) {
        TestMatch match({1, 1});
        match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
        match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
        match.state.settings.fixed_wind = true;
        match.state.settings.turn_seconds = 30;
        match.state.wormhead_rules = WormheadRules{.turn_mode = WormheadTurnMode::SEQUENTIAL, .turn_end = policy};
        ManagerTurnBlock& turn = match.manager().turn;
        turn.scheduler_team_count = 2;
        turn.cursors.teams[0] = 1;
        turn.cursors.teams[1] = 2;
        turn.cursors.alliance = 1;
        return match;
    };

    // SETTLE waits for busy projectiles and physics_countdown before advancing.
    TestMatch settle = make_match(WormheadTurnEndPolicy::SETTLE);
    start(settle, 1);
    settle.manager().turn.retreat_expired = 1;
    settle.manager().turn.worm_turn_ended = 1;
    settle.team(1).block.busy = 1;
    settle.state.data.frame.physics_countdown = 12;
    update(settle);
    CHECK(settle.manager().turn.team == 1u);
    CHECK(settle.team(1).block.has_turn == 1);
    settle.team(1).block.busy = 0;
    update(settle);
    CHECK(settle.manager().turn.team == 0u);
    CHECK(settle.manager().turn.turn_end_phase == 1u);
    update(settle);
    CHECK(settle.manager().turn.team == 0u);

    // IMMEDIATE ends the turn even while busy, skips status-line and reaction
    // delays, and starts the next team's turn while physics_countdown stays
    // nonzero.
    TestMatch immediate = make_match(WormheadTurnEndPolicy::IMMEDIATE);
    start(immediate, 1);
    CHECK(immediate_turn_end(immediate.state));
    CHECK_FALSE(simultaneous_active(immediate.state));
    CHECK_FALSE(immediate.state.simultaneous_turns.has_value());
    // Team 1's opening turn-start line is still queued in the line buffer.
    CHECK(immediate.state.transient.lines.head != immediate.state.transient.lines.tail);
    immediate.manager().turn.retreat_expired = 1;
    immediate.manager().turn.worm_turn_ended = 1;
    immediate.team(1).block.busy = 1;
    immediate.state.data.frame.physics_countdown = 12;
    update(immediate);
    CHECK(immediate.manager().turn.team == 0u);
    CHECK(immediate.manager().turn.turn_end_phase == 1u);
    CHECK(immediate.team(1).block.has_turn == 0);

    // Next update starts team 2 despite physics_countdown, busy, and the
    // queued turn-start line, without queueing a premature "missed" line.
    immediate.state.data.frame.physics_countdown = 12;
    immediate.manager().frame.team_count = 2;
    immediate.manager().frame.panel_shown = 0;
    immediate.record(1, 1).pending_damage = 1;
    immediate.worm(1, 1).block.damage_taken = 1;
    immediate.manager().turn.water_rise_pending = 0;
    immediate.manager().turn.drop_pending = 0;
    immediate.state.settings.hurt_keeps_turn = false;
    immediate.manager().turn.poison_pending = 1;
    immediate.worm(2, 1).block.poison = 10;
    update(immediate);
    CHECK(immediate.record(2, 1).health == 90);
    CHECK(immediate.record(2, 1).pending_damage == 0u);
    CHECK(immediate.manager().turn.team == 2u);
    CHECK(immediate.team(2).block.has_turn == 1);
    CHECK(immediate.team(1).block.busy == 1);
    CHECK(immediate.state.data.frame.physics_countdown == 12);
    tell(immediate, MessageId::WALK_LEFT, {2});
    CHECK(immediate.worm(2, 1).block.left_held == 1u);
    CHECK(immediate.record(1, 1).pending_damage == 0u);
    // Team 2's TURN_START_LIST replaced team 1's line (clear = 1), no extra
    // reaction line was appended.
    CHECK(immediate.state.transient.lines.head == 1u);
    CHECK(immediate.state.transient.lines.tail == 0u);
}

TEST_CASE("simultaneous IMMEDIATE starts the next window while physics and busy effects continue",
          "[simultaneous turns]") {
    TestMatch match = simultaneous_match({1, 1});
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    start(match, 1);

    CHECK(immediate_turn_end(match.state));
    CHECK(simultaneous_active(match.state));
    CHECK(simultaneous_settled(match.state));
    // Window 1's opening turn-start line is still queued in the line buffer.
    CHECK(match.state.transient.lines.head != match.state.transient.lines.tail);

    match.state.data.frame.physics_countdown = 12;
    match.state.transient.lose_control_timer = 12;
    match.team(1).block.busy = 1;
    match.team(2).block.walking_shots = 1;
    match.team(2).block.detonators_out = 1;
    CHECK(simultaneous_settled(match.state));

    // A team whose retreat expired ends its turn immediately even while busy.
    match.state.simultaneous_turns.value().teams[0].retreat_expired = 1;
    match.state.simultaneous_turns.value().teams[1].retreat_expired = 1;
    update(match);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);

    // Next update starts window 2 immediately while physics, busy, and the
    // queued turn-start line are still present.
    match.state.data.frame.physics_countdown = 12;
    match.manager().frame.team_count = 2;
    match.manager().turn.water_rise_pending = 0;
    match.manager().turn.drop_pending = 0;
    match.state.settings.hurt_keeps_turn = false;
    match.manager().turn.poison_pending = 1;
    match.worm(2, 1).block.poison = 10;
    update(match);
    CHECK(match.manager().turn.turn_time_left_ms == 1000 * match.state.settings.turn_seconds);
    CHECK(match.record(2, 1).health == 90);
    CHECK(match.record(2, 1).pending_damage == 0u);
    CHECK(match.manager().turn.team == 1u);
    CHECK(simultaneous_turn(match.state));
    CHECK(active(match, 1));
    CHECK(active(match, 2));
    CHECK(match.team(1).block.busy == 1);
    CHECK(match.state.data.frame.physics_countdown == 12);
    tell(match, MessageId::WALK_LEFT, {2});
    CHECK(match.worm(2, 1).block.left_held == 1u);
}
