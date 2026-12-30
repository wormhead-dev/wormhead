// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turns with IMMEDIATE turn end: every team's own turn
// clock, and the gate an online match waits at between two rounds.
#include <manager/lines.hh>
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/round_gate.hh>
#include <match/simultaneous_turns.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <turn/team_turn_policy.hh>
#include <turn/turn_policy.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/messages/crate_bonus.hh>
#include <wh/sim/messages/round_messages.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/round_gate.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <type_traits>
#include <utility>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

constexpr std::int32_t TURN_MS = 30000;

TestMatch immediate_match(std::initializer_list<int> worms) {
    TestMatch match(worms);
    Settings& settings = match.state.settings;
    settings.logic_version = WORMHEAD_LOGIC_VERSION;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    settings.fixed_wind = true;
    settings.turn_seconds = TURN_MS / 1000;
    settings.retreat_seconds = 3;
    settings.min_retreat_seconds = 1;
    settings.retreat_on_timeout = true;
    match.state.wormhead_rules =
        WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    match.manager().frame.team_count = static_cast<std::int32_t>(worms.size());
    ManagerTurnBlock& turn = match.manager().turn;
    turn.scheduler_team_count = static_cast<std::uint32_t>(worms.size());
    for (std::uint32_t team = 1; team <= worms.size(); ++team) {
        turn.cursors.teams[team - 1] = team;
    }

    return match;
}

// An online match between two turns.
TestMatch online_match(std::initializer_list<int> worms) {
    TestMatch match = immediate_match(worms);
    match.state.setup.network = true;
    match.manager().turn.turn_end_phase = 1;
    return match;
}

template <typename F>
void on_manager(TestMatch& match, const F& act) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            act(object, delivery);
        }
    });
}

void start(TestMatch& match, std::int32_t team) {
    on_manager(match, [&](Manager& manager, MatchDelivery& delivery) { start_turn(manager, delivery, team); });
}

void update(TestMatch& match, int frames = 1) {
    for (int frame = 0; frame < frames; ++frame) {
        on_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
    }
}

void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words, ObjectId sender = NO_OBJECT) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .sender = sender, .payload = payload, .size = PAYLOAD_SIZE});
}

void tell(TestMatch& match, const Command& command) {
    match.deliver(match.root, Message{.id = command.id, .payload = command.payload, .size = command.size});
}

SimultaneousTeamTurn& turn_of(TestMatch& match, std::uint32_t team) {
    return match.state.simultaneous_turns.value().teams[team - 1];
}

// Makes `team` one of `player`'s.
void give_team(TestMatch& match, std::uint32_t team, std::int8_t player) {
    match.state.settings.roster[team - 1].player = player;
    match.state.data.teams.teams[team - 1].player = player;
}

// Opens the next round for every team and starts its turns.
void open_round_for_all(TestMatch& match) {
    wait_for_round(match.manager(), match.state);
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
}

void end_round(TestMatch& match) {
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_simultaneous_turns(manager, delivery); });
}

}  // namespace

TEST_CASE("each team of an Immediate window runs out of time by itself", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    start(match, 1);
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);
    CHECK(turn_of(match, 2).time_left_ms == TURN_MS);

    turn_of(match, 1).time_left_ms = 2 * FRAME_MS;
    update(match);
    CHECK_FALSE(simultaneous_time_over(match.state, 1));
    CHECK(match.manager().turn.turn_time_left_ms == TURN_MS - FRAME_MS);
    update(match);
    CHECK(simultaneous_time_over(match.state, 1));
    CHECK_FALSE(simultaneous_time_over(match.state, 2));

    // Its retreat is the scheme's, and the other team plays on.
    update(match);
    CHECK(turn_of(match, 1).retreat_time_total_ms == 3000u);
    CHECK_FALSE(simultaneous_clock_shown(match.state, 1));
    CHECK(simultaneous_clock_shown(match.state, 2));
    CHECK(turn_of(match, 2).retreat_time_ms == 0u);
    CHECK(match.manager().turn.timer_target != 0u);
    update(match, 3000 / FRAME_MS + 2);
    CHECK_FALSE(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));

    // The timer box goes away with the last clock.
    turn_of(match, 2).time_left_ms = FRAME_MS;
    update(match, 2);
    CHECK_FALSE(simultaneous_clock_shown(match.state, 2));
    CHECK(match.manager().turn.timer_target == 0u);
    CHECK_FALSE(simultaneous_time_over(match.state, 3));
    CHECK_FALSE(simultaneous_clock_shown(match.state, 3));
}

TEST_CASE("each team of an Immediate window waits out its own hot seat delay", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    match.state.settings.ready_seconds = 5;
    start(match, 1);
    CHECK(turn_of(match, 1).timer_held == 1);
    CHECK(turn_of(match, 2).timer_held == 1);
    CHECK(match.manager().turn.timer_frozen == 1u);
    update(match, 3);
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);
    CHECK(turn_of(match, 2).time_left_ms == TURN_MS);

    // Team 2's first key ends its own delay alone.
    tell(match, MessageId::KEY_PRESSED, {2});
    CHECK(turn_of(match, 1).timer_held == 1);
    CHECK(turn_of(match, 2).timer_held == 0);
    CHECK(match.manager().turn.timer_frozen == 0u);
    update(match, 3);
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);
    CHECK(turn_of(match, 2).time_left_ms == TURN_MS - 3 * FRAME_MS);

    // A held clock is not over, whatever it shows.
    turn_of(match, 1).time_left_ms = 0;
    CHECK_FALSE(simultaneous_time_over(match.state, 1));

    // The notice of a team that plays no turn is the manager's own clock's.
    match.manager().turn.last_team = 0;
    tell(match, MessageId::WAIT, {});
    CHECK(match.manager().turn.timer_frozen == 1u);
    CHECK(turn_of(match, 2).timer_held == 0);
}

TEST_CASE("an Immediate team's extra time is its own", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    start(match, 1);
    tell(match, MessageId::CRATE_BONUS, {7, 10}, match.worm_id(2, 1));
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);
    CHECK(turn_of(match, 2).time_left_ms == TURN_MS + 10000);
    CHECK(match.state.data.teams.teams[1].hud_figure == 7);

    // A bonus nobody in the window asked for goes to the shown team, as in
    // the original game.
    tell(match, MessageId::CRATE_BONUS, {3, 1}, match.landscape);
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS + 1000);
    tell(match, MessageId::CRATE_BONUS, {3, 1});
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS + 2000);

    // Double Time doubles the time of the team that holds it.
    TestMatch doubled = immediate_match({1, 1});
    start(doubled, 1);
    doubled.state.data.teams.inventories[1].counts[weapon_index(Weapon::DOUBLE_TIME)] = 1;
    update(doubled);
    CHECK(turn_of(doubled, 1).time_left_ms == TURN_MS - FRAME_MS);
    CHECK(turn_of(doubled, 2).time_left_ms == 2 * (TURN_MS - FRAME_MS));
    CHECK(turn_of(doubled, 1).time_doublings == 0u);
    CHECK(turn_of(doubled, 2).time_doublings == 1u);
    CHECK(doubled.manager().turn.turn_time_doublings == 0u);
}

TEST_CASE("the time of a team that plays no Immediate turn is the match's own", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    start(match, 1);
    tell(match, MessageId::END_TURN, {2});
    REQUIRE_FALSE(simultaneous_plays(match.state, 2));
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) {
        MatchState& state = delivery.context();
        CHECK(&turn_policy(state).teams().turn_time_left_ms(state, manager.turn, 2) == &manager.turn.turn_time_left_ms);
        CHECK(&turn_policy(state).teams().turn_time_doublings(state, manager.turn, 2) ==
              &manager.turn.turn_time_doublings);
    });
}

TEST_CASE("the timer box stays while the shown Immediate team retreats", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    match.state.setup.weapons[1].starts_retreat = 1;
    match.state.setup.weapons[1].retreat_time = 3000;
    start(match, 1);
    REQUIRE(match.manager().turn.team == 1u);
    const auto shown = match.manager().turn.timer_target;
    REQUIRE(shown != 0u);
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(turn_of(match, 1).retreat_active == 1);
    CHECK(match.manager().turn.timer_target == shown);
}

TEST_CASE("an Immediate team's time is up only once its worm is free", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    start(match, 1);
    turn_of(match, 2).time_left_ms = 0;
    match.record(2, 1).turn_running = 1;
    update(match, 5);
    CHECK(simultaneous_clock_shown(match.state, 2));

    // Between the shots of a burst the worm is let go first, though another
    // team's blast still moves the land.
    match.record(2, 1).turn_running = 0;
    turn_of(match, 2).worm_turn_ended = 1;
    match.state.data.frame.physics_countdown = 50;
    update(match);
    CHECK(turn_of(match, 2).worm_turn_ended == 0);
    CHECK(simultaneous_clock_shown(match.state, 2));
    update(match);
    CHECK_FALSE(simultaneous_clock_shown(match.state, 2));
    CHECK(simultaneous_plays(match.state, 2));

    // Every clock at nothing, and every worm still busy.
    TestMatch busy = immediate_match({1, 1});
    start(busy, 1);
    for (std::uint32_t team = 1; team <= 2; ++team) {
        turn_of(busy, team).time_left_ms = FRAME_MS;
        busy.record(team, 1).turn_running = 1;
    }

    update(busy, 3);
    CHECK(busy.manager().turn.turn_time_left_ms == 0);
    CHECK(simultaneous_clock_shown(busy.state, 1));
    CHECK(simultaneous_clock_shown(busy.state, 2));

    // A burst's own shot is still on: the worm waits for it.
    TestMatch burst = immediate_match({1, 1});
    start(burst, 1);
    turn_of(burst, 1).worm_turn_ended = 1;
    burst.record(1, 1).turn_running = 1;
    update(burst);
    CHECK(turn_of(burst, 1).worm_turn_ended == 1);
    CHECK(turn_of(burst, 1).time_left_ms == TURN_MS);
}

TEST_CASE("an Immediate turn with no worm to retreat ends with its time", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1, 1, 1});
    start(match, 1);
    match.state.settings.hurt_keeps_turn = true;
    match.record(2, 1).health = 0;
    turn_of(match, 2).worm_turn_ended = 1;
    turn_of(match, 2).time_left_ms = 0;
    match.state.data.teams.teams[2].active_worm = 0;
    turn_of(match, 3).time_left_ms = 0;
    match.state.data.teams.teams[3].active_worm = 9;
    turn_of(match, 4).time_left_ms = 0;
    update(match);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK_FALSE(simultaneous_plays(match.state, 3));
    CHECK_FALSE(simultaneous_plays(match.state, 4));
    CHECK(simultaneous_plays(match.state, 1));

    // A scheme without the retreat at the turn's end: the turn is over, and
    // with the last one the window is.
    TestMatch plain = immediate_match({1, 1});
    plain.state.settings.retreat_on_timeout = false;
    start(plain, 1);
    turn_of(plain, 1).time_left_ms = 0;
    turn_of(plain, 2).time_left_ms = 0;
    update(plain);
    CHECK_FALSE(simultaneous_turn(plain.state));
    CHECK(plain.manager().turn.team == 0u);
}

TEST_CASE("an Immediate turn is over once its worm lies still without health", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({2, 2});
    match.state.settings.hurt_keeps_turn = true;
    start(match, 1);
    const std::uint32_t first = match.state.data.teams.teams[0].active_worm;
    const std::uint32_t second = match.state.data.teams.teams[1].active_worm;
    match.record(1, first).health = 0;
    match.record(1, first).pending_damage = 40;
    match.worm(1, first).entity.block.speed_x = wh::math::Fixed::from_int(1);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(turn_of(match, 1).worm_turn_ended == 1);
    CHECK(match.record(1, first).pending_damage == 0u);

    // The blast still carries it.
    update(match, 3);
    CHECK(simultaneous_plays(match.state, 1));
    match.worm(1, first).entity.block.speed_x = {};
    match.record(1, first).control_state = WormState::TUMBLING;
    update(match);
    CHECK(simultaneous_plays(match.state, 1));

    match.record(1, first).control_state = WormState::IDLE;
    update(match);
    CHECK_FALSE(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));
    CHECK(turn_of(match, 2).worm_turn_ended == 0);

    // A shot of another team's still in flight doesn't hold it up, and with
    // the last turn the window is over.
    match.record(2, second).health = 0;
    match.record(2, second).pending_damage = 40;
    match.worm(2, second).entity.block.speed_x = wh::math::Fixed::from_int(1);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(simultaneous_plays(match.state, 2));
    match.worm(2, second).entity.block.speed_x = {};
    match.state.data.frame.physics_countdown = 50;
    update(match);
    CHECK_FALSE(simultaneous_turn(match.state));

    // Nor does a worm that is no longer there.
    TestMatch drowned = immediate_match({2, 2});
    drowned.state.settings.hurt_keeps_turn = true;
    start(drowned, 1);
    const std::uint32_t gone = drowned.state.data.teams.teams[0].active_worm;
    drowned.record(1, gone).health = 0;
    turn_of(drowned, 1).worm_turn_ended = 1;
    drowned.state.objects.remove(drowned.worm_id(1, gone));
    drowned.state.objects.sweep();
    drowned.state.data.frame.physics_countdown = 0;
    update(drowned);
    CHECK_FALSE(simultaneous_plays(drowned.state, 1));
    CHECK(simultaneous_plays(drowned.state, 2));
}

TEST_CASE("a mortally hurt worm comes to rest while another team keeps moving", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({2, 2, 2});
    match.state.setup.network = true;
    match.state.settings.hurt_keeps_turn = true;
    start(match, 1);
    const std::uint32_t active = match.state.data.teams.teams[1].active_worm;
    auto& record = match.record(2, active);
    record.health = 0;
    record.pending_damage = 1;
    auto& body = match.worm(2, active).entity.block;
    body.speed_x = wh::math::Fixed::from_int(1);
    match.state.data.frame.physics_countdown = 12;
    update(match, 3);
    REQUIRE(simultaneous_plays(match.state, 2));
    body.speed_x = {};
    record.control_state = WormState::TUMBLING;
    update(match);
    REQUIRE(simultaneous_plays(match.state, 2));
    record.control_state = WormState::IDLE;
    REQUIRE(match.state.data.frame.physics_countdown != 0);
    update(match);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(record.pending_damage == 0u);
    CHECK(simultaneous_plays(match.state, 3));
}

TEST_CASE("a mortally hurt worm's turn lasts while what it began still runs", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({2, 2, 2});
    match.state.setup.network = true;
    match.state.settings.hurt_keeps_turn = true;
    start(match, 1);
    const std::uint32_t active = match.state.data.teams.teams[1].active_worm;
    auto& record = match.record(2, active);
    record.health = 0;
    record.turn_running = 1;
    match.state.data.frame.physics_countdown = 12;
    update(match);
    REQUIRE(simultaneous_plays(match.state, 2));

    // Its lost health was shown when it was hit.
    record.turn_running = 0;
    REQUIRE(match.state.data.frame.physics_countdown != 0);
    update(match);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(simultaneous_plays(match.state, 3));
}

TEST_CASE("an Immediate team's clock waits for its own worm when the scheme says so",
          "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1, 1, 1});
    match.state.settings.timer_waits_for_worm = true;
    start(match, 1);
    match.record(2, 1).turn_running = 1;
    match.state.data.teams.teams[2].active_worm = 0;
    match.state.data.teams.teams[3].active_worm = 9;
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) {
        CHECK(turn_policy(delivery.context()).teams().timer_runs(delivery.context(), manager.turn));
        turn_policy(delivery.context()).teams().count_turn_time(manager.turn, delivery);
    });
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS - FRAME_MS);
    CHECK(turn_of(match, 2).time_left_ms == TURN_MS);
    CHECK(turn_of(match, 3).time_left_ms == TURN_MS - FRAME_MS);
    CHECK(turn_of(match, 4).time_left_ms == TURN_MS - FRAME_MS);
}

TEST_CASE("the teams' own clocks are in an Immediate match's checksum and in no other's",
          "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    start(match, 1);
    const auto differs = [&](auto change) {
        const SimultaneousTurnState saved = match.state.simultaneous_turns.value();
        const std::uint32_t before = simultaneous_checksum(match.state);
        change(turn_of(match, 2));
        const bool changed = simultaneous_checksum(match.state) != before;
        CHECK_FALSE(match.state.simultaneous_turns.value() == saved);
        match.state.simultaneous_turns = saved;
        return changed;
    };
    const auto time = [](SimultaneousTeamTurn& turn) { turn.time_left_ms = 5; };
    const auto doublings = [](SimultaneousTeamTurn& turn) { turn.time_doublings = 5; };
    const auto held = [](SimultaneousTeamTurn& turn) { turn.timer_held = 1; };
    CHECK(differs(time));
    CHECK(differs(doublings));
    CHECK(differs(held));
    match.state.wormhead_rules.value().turn_end = WormheadTurnEndPolicy::SETTLE;
    CHECK_FALSE(differs(time));
    CHECK_FALSE(differs(doublings));
    CHECK_FALSE(differs(held));
}

TEST_CASE("an online Immediate match waits for its round to open", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1});
    CHECK(rounds_gated(match.state));
    CHECK_FALSE(round_waiting(match.state));

    // Nothing opens a round before the match waits for one.
    tell(match, open_round(ALL_ROUND_TEAMS));
    CHECK(match.state.round_gate == RoundGate{});
    update(match);
    CHECK(round_waiting(match.state));
    const std::uint32_t waiting = match_checksum(match.state);
    update(match, 10);
    CHECK(round_waiting(match.state));
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.state.round_gate.placing_team == 0);

    tell(match, open_round(ALL_ROUND_TEAMS));
    CHECK(match.state.round_gate.phase == RoundGatePhase::OPENING);
    CHECK(match_checksum(match.state) != waiting);
    update(match);
    CHECK(match.state.round_gate.phase == RoundGatePhase::PASSED);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK(simultaneous_plays(match.state, 2));
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);

    // No other match has a gate.
    TestMatch offline = immediate_match({1, 1});
    offline.manager().turn.turn_end_phase = 1;
    update(offline);
    CHECK_FALSE(rounds_gated(offline.state));
    CHECK(simultaneous_turn(offline.state));
    CHECK(round_gate_checksum(offline.state) == 0u);
    TestMatch settle = online_match({1, 1});
    settle.state.wormhead_rules.value().turn_end = WormheadTurnEndPolicy::SETTLE;
    CHECK_FALSE(rounds_gated(settle.state));
    TestMatch sequential = online_match({1, 1});
    sequential.state.wormhead_rules.value().turn_mode = WormheadTurnMode::SEQUENTIAL;
    CHECK_FALSE(rounds_gated(sequential.state));
}

TEST_CASE("a recorded online Immediate match waits for its rounds as the match did",
          "[simultaneous turns][round gate]") {
    // Its playback has no network: the recording says how it was played, or
    // else its players do.
    TestMatch recorded = immediate_match({1, 1});
    recorded.state.settings.plays_recording = true;
    recorded.state.settings.participant_count = 2;
    CHECK(rounds_gated(recorded.state));
    recorded.manager().turn.turn_end_phase = 1;
    update(recorded);
    CHECK(round_waiting(recorded.state));

    recorded.state.settings.participant_count = 1;
    CHECK_FALSE(rounds_gated(recorded.state));

    // A host who played alone waited at the gates too.
    recorded.state.setup.recorded_over_network = true;
    CHECK(rounds_gated(recorded.state));
    recorded.state.settings.participant_count = 2;
    recorded.state.setup.recorded_over_network = false;
    CHECK_FALSE(rounds_gated(recorded.state));

    // Over a network the players' count says nothing.
    TestMatch online = online_match({1, 1});
    online.state.settings.participant_count = 1;
    CHECK(rounds_gated(online.state));
}

TEST_CASE("a round opened for some teams starts the same turn and quietly ends the others'",
          "[simultaneous turns][round gate]") {
    TestMatch whole = online_match({1, 1, 1});
    TestMatch alone = online_match({1, 1, 1});
    for (TestMatch* const match : {&whole, &alone}) {
        match->state.settings.fixed_wind = false;
        match->state.settings.max_wind = 100;
        match->state.setup.map_width = 1920;
        update(*match);
    }

    tell(whole, open_round(ALL_ROUND_TEAMS));
    update(whole);
    tell(alone, open_round(0x02));
    update(alone);
    CHECK_FALSE(simultaneous_plays(alone.state, 1));
    CHECK(simultaneous_plays(alone.state, 2));
    CHECK_FALSE(simultaneous_plays(alone.state, 3));
    CHECK(alone.state.data.teams.teams[1].active_worm == whole.state.data.teams.teams[1].active_worm);
    CHECK(alone.manager().turn.team == whole.manager().turn.team);
    CHECK(alone.state.data.random.match_random == whole.state.data.random.match_random);
    CHECK(alone.state.transient.lines.tail == whole.state.transient.lines.tail);

    // The turn is over with the one team's.
    tell(alone, MessageId::END_TURN, {2});
    CHECK_FALSE(simultaneous_turn(alone.state));
    CHECK(alone.state.data.frame.turn_team == 0u);
}

TEST_CASE("the online round that places a worm is the placing team's alone", "[simultaneous turns][round gate]") {
    const auto placing = [] {
        TestMatch match = online_match({1, 1, 1});
        match.manager().turn.cursors.placing_worms = 1;
        match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
        match.record(2, 1).control_state = WormState::AWAITING_SPAWN;
        update(match);
        return match;
    };
    TestMatch match = placing();
    REQUIRE(round_waiting(match.state));
    CHECK(match.state.round_gate.placing_team == 1);
    CHECK(round_team(match.state, 0) == 1u);
    CHECK(round_team(match.state, 1) == 0u);

    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    CHECK(match.manager().turn.team == 1u);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.manager().turn.turn_time_left_ms == MANUAL_PLACEMENT_TIME_MS);

    // The placement's time can be cut, for the placing team alone.
    match.manager().turn.timer_frozen = 1;
    tell(match, turn_time_up(2));
    CHECK(match.manager().turn.turn_time_left_ms == MANUAL_PLACEMENT_TIME_MS);
    tell(match, turn_time_up(1));
    CHECK(match.manager().turn.turn_time_left_ms == 0);
    CHECK(match.manager().turn.timer_frozen == 0u);

    // The placing team leaves as its round opens: the match waits for a round
    // of the next one's.
    TestMatch left = placing();
    tell(left, open_round(ALL_ROUND_TEAMS));
    left.state.data.teams.teams[0].eliminated = 1;
    update(left);
    CHECK(round_waiting(left.state));
    CHECK(left.state.round_gate.placing_team == 2);
    CHECK(left.manager().turn.team == 0u);
}

TEST_CASE("a team's turn time can be cut short without a word", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1});
    match.state.settings.ready_seconds = 5;
    update(match);
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    const auto lines = match.state.transient.lines.tail;
    tell(match, turn_time_up(0));
    tell(match, turn_time_up(7));
    tell(match, turn_time_up(2));
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);
    CHECK(turn_of(match, 2).time_left_ms == 0);
    CHECK(turn_of(match, 2).timer_held == 0);
    update(match);
    CHECK_FALSE(simultaneous_clock_shown(match.state, 2));
    CHECK(simultaneous_plays(match.state, 2));
    update(match, 3000 / FRAME_MS + 2);
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    CHECK(match.state.transient.lines.tail == lines);

    // A team whose turn is over, and a match without rounds, have none to cut.
    tell(match, turn_time_up(2));
    CHECK(turn_of(match, 1).time_left_ms == TURN_MS);
    TestMatch offline = immediate_match({1, 1});
    start(offline, 1);
    tell(offline, turn_time_up(1));
    CHECK(turn_of(offline, 1).time_left_ms == TURN_MS);
}

TEST_CASE("a round tells what a team has left of its turn", "[simultaneous turns][round gate]") {
    TestMatch match = immediate_match({1, 1});
    CHECK_FALSE(round_time_left_ms(match.state, 1).has_value());
    start(match, 1);
    CHECK(round_time_left_ms(match.state, 1) == TURN_MS);
    turn_of(match, 2).time_left_ms = 0;
    update(match);
    REQUIRE_FALSE(simultaneous_clock_shown(match.state, 2));
    CHECK(round_time_left_ms(match.state, 2) == static_cast<std::int32_t>(turn_of(match, 2).retreat_time_ms));
    CHECK_FALSE(round_time_left_ms(match.state, 0).has_value());

    // A shot in the air has stopped the turn's clock, and the retreat's has
    // yet to start; nor has the turn any time once the retreat is over.
    turn_of(match, 1).retreat_active = 1;
    CHECK_FALSE(round_time_left_ms(match.state, 1).has_value());
    turn_of(match, 1).retreat_active = 0;
    turn_of(match, 1).retreat_expired = 1;
    CHECK_FALSE(round_time_left_ms(match.state, 1).has_value());

    // The round that places a worm has the match's own clock.
    TestMatch placing = online_match({1, 1});
    placing.state.data.frame.turn_team = 2;
    placing.manager().turn.turn_time_left_ms = 7000;
    CHECK(round_time_left_ms(placing.state, 2) == 7000);
    CHECK_FALSE(round_time_left_ms(placing.state, 1).has_value());
    placing.manager().turn.retreat_time_ms = 3000;
    CHECK(round_time_left_ms(placing.state, 2) == 3000);
}

TEST_CASE("the most a round may take follows the scheme's times", "[simultaneous turns][round gate]") {
    Settings settings{};
    settings.ready_seconds = 5;
    settings.turn_seconds = 45;
    settings.retreat_seconds = 3;
    settings.min_retreat_seconds = 0;
    CHECK(round_most_frames(settings) == (5U + 4U * 45U + 2U * 3U + 10U) * 50U);

    // Placing a worm has ten seconds, whatever the turn has.
    settings.turn_seconds = 1;
    settings.min_retreat_seconds = 4;
    CHECK(round_most_frames(settings) == (5U + 10U + 2U * 4U + 10U) * 50U);

    // A turn without end is still a round with one.
    settings.turn_seconds = 0x8000;
    CHECK(round_most_frames(settings) == (5U + 180U + 2U * 4U + 10U) * 50U);
}

TEST_CASE("a turn that never ends is over once its round has had its longest time",
          "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1});
    const auto longest = static_cast<int>(round_longest_frames(match.state.settings));
    CHECK(longest > static_cast<int>(round_most_frames(match.state.settings)));
    update(match);
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    REQUIRE(simultaneous_plays(match.state, 1));

    // Its worm is never done with what it is doing; the other's turn has ended
    // by itself.
    const std::uint32_t worm = match.state.data.teams.teams[0].active_worm;
    match.record(1, worm).turn_running = 1;
    update(match, longest);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK_FALSE(simultaneous_plays(match.state, 2));
    update(match);
    CHECK_FALSE(simultaneous_turn(match.state));
    CHECK(match.state.data.frame.turn_team == 0u);
    match.record(1, worm).turn_running = 0;
    update(match, 3);
    REQUIRE(round_waiting(match.state));

    // The next round has its whole time.
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    CHECK(simultaneous_plays(match.state, 1));
    CHECK(match.state.round_gate.frames == 0u);
    const std::uint32_t opened = round_gate_checksum(match.state);
    update(match, 10);
    CHECK(match.state.round_gate.frames == 10u);
    CHECK(round_gate_checksum(match.state) != opened);

    // Between two turns there is none to end.
    TestMatch between = online_match({1, 1});
    between.state.round_gate.frames = static_cast<std::uint32_t>(longest);
    update(between);
    CHECK(round_waiting(between.state));
    CHECK(between.state.round_gate.frames == 0u);

    // A match without a gate has no such time.
    TestMatch offline = immediate_match({1, 1});
    start(offline, 1);
    offline.record(1, offline.state.data.teams.teams[0].active_worm).turn_running = 1;
    update(offline, longest + 1);
    CHECK(simultaneous_plays(offline.state, 1));
    CHECK(offline.state.round_gate.frames == 0u);
}

TEST_CASE("a turn that places a worm ends with its round's longest time too", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1});
    match.manager().turn.cursors.placing_worms = 1;
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    update(match);
    REQUIRE(round_waiting(match.state));
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    REQUIRE(match.state.data.frame.turn_team != 0u);
    REQUIRE_FALSE(simultaneous_turn(match.state));
    match.state.round_gate.frames = round_longest_frames(match.state.settings);
    update(match);
    CHECK(match.manager().turn.turn_end_phase != 0u);
    CHECK(match.manager().turn.team == 0u);
}

TEST_CASE("a match is decided once its last round has had its longest time", "[simultaneous turns][round gate]") {
    const auto decided = [](std::uint32_t frames) {
        TestMatch match = online_match({1, 1});
        match.state.round_gate.frames = frames;
        match.record(2, 1).health = 0;
        match.record(2, 1).control_state = WormState::DEAD;
        match.state.data.teams.teams[1].eliminated = 1;
        for (int step = 0; step < 5; ++step) {
            // Something never comes to rest.
            match.state.data.frame.physics_countdown = 12;
            on_manager(match, [](Manager& manager, MatchDelivery& delivery) { finish_turn_frame(manager, delivery); });
        }

        return match.manager().turn.round_over != 0;
    };
    CHECK_FALSE(decided(0));
    CHECK(decided(round_longest_frames(online_match({1, 1}).state.settings) + 1));
}

TEST_CASE("a player's team in a round is the first that can still play", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1, 1});
    match.state.settings.roster[2].player = 0;
    CHECK(round_team(match.state, 0) == 1u);
    match.record(1, 1).health = 0;
    CHECK(round_team(match.state, 0) == 3u);
    match.state.data.teams.teams[2].eliminated = 1;
    CHECK(round_team(match.state, 0) == 0u);
    CHECK(round_team(match.state, 1) == 2u);
    match.state.settings.roster[1].passive = 1;
    CHECK_FALSE(team_in_play(match.state, 2));
    CHECK_FALSE(team_in_play(match.state, 0));
    CHECK_FALSE(team_in_play(match.state, 4));
    CHECK_FALSE(team_in_play(match.state, SIMULTANEOUS_TEAM_SLOTS + 1));
    match.state.data.teams.teams[0].worm_count = 0;
    CHECK_FALSE(team_in_play(match.state, 1));
}

TEST_CASE("a departure at the opening cannot change the other ally's share", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1, 1});
    match.set_alliance(2, 0);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    auto& stock = match.state.data.teams.inventories[0];
    stock.counts[GUN] = 3;
    update(match);
    REQUIRE(round_waiting(match.state));
    const auto checksum = match_checksum(match.state);
    ++stock.counts[GUN];
    CHECK(match_checksum(match.state) != checksum);
    --stock.counts[GUN];
    tell(match, open_round(ALL_ROUND_TEAMS));
    tell(match, MessageId::SURRENDER, {1});
    update(match);
    REQUIRE(simultaneous_plays(match.state, 2));
    CHECK(weapon_counts(match.state, 2)[GUN] == 1);
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_simultaneous_turns(manager, delivery); });
    CHECK(stock.counts[GUN] == 3);
}

TEST_CASE("allies divide shots before a round and pool what is left when it ends", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1, 1});
    match.set_alliance(2, 0);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    constexpr auto ROPE = static_cast<std::size_t>(Weapon::NINJA_ROPE);
    constexpr auto BOMB = static_cast<std::size_t>(Weapon::GRENADE);
    constexpr auto DELAYED = static_cast<std::size_t>(Weapon::TELEPORT);
    auto& stock = match.state.data.teams.inventories[0];
    stock.counts[GUN] = 1;
    stock.counts[ROPE] = 5;
    stock.counts[BOMB] = -1;
    stock.counts[DELAYED] = 3;
    stock.flags[DELAYED] = 10;
    wait_for_round(match.manager(), match.state);
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    REQUIRE(weapon_counts(match.state, 1)[GUN] == 1);
    REQUIRE(weapon_counts(match.state, 2)[GUN] == 0);
    CHECK(weapon_counts(match.state, 1)[ROPE] == 3);
    CHECK(weapon_counts(match.state, 2)[ROPE] == 2);
    CHECK(available_ammo(match.state, 1, Weapon::GRENADE) == -1);
    CHECK(available_ammo(match.state, 2, Weapon::GRENADE) == -1);
    CHECK(available_ammo(match.state, 1, Weapon::TELEPORT) == 0);
    CHECK_FALSE(match.state.round_gate.shares[2].has_value());
    CHECK_FALSE(reserve_simultaneous_ammo(match.state, 2, Weapon::HANDGUN, false));

    SECTION("one ally leaves with shots to spare and the round closes early") {
        REQUIRE(reserve_simultaneous_ammo(match.state, 2, Weapon::NINJA_ROPE, false));
        tell(match, MessageId::SURRENDER, {2});
        REQUIRE_FALSE(simultaneous_plays(match.state, 2));
        CHECK(weapon_counts(match.state, 1)[ROPE] == 3);
        CHECK(alliance_stock(match.state, 0)[ROPE] == 4);
        match.state.round_gate.frames = round_longest_frames(match.state.settings);
        on_manager(match, [](Manager& manager, MatchDelivery& delivery) { run_round_time(manager, delivery); });
        CHECK_FALSE(simultaneous_turn(match.state));
        CHECK(stock.counts[ROPE] == 4);
        CHECK(stock.counts[GUN] == 1);
        CHECK(stock.counts[BOMB] == -1);
        CHECK(stock.counts[DELAYED] == 3);
    }

    SECTION("the next round gives the spare shot to the other ally") {
        on_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_simultaneous_turns(manager, delivery); });
        REQUIRE(stock.counts[GUN] == 1);
        wait_for_round(match.manager(), match.state);
        tell(match, open_round(ALL_ROUND_TEAMS));
        update(match);
        CHECK_FALSE(reserve_simultaneous_ammo(match.state, 1, Weapon::HANDGUN, false));
        CHECK(reserve_simultaneous_ammo(match.state, 2, Weapon::HANDGUN, false));
        CHECK(weapon_counts(match.state, 1)[ROPE] == 2);
        CHECK(weapon_counts(match.state, 2)[ROPE] == 3);
        on_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_simultaneous_turns(manager, delivery); });
        CHECK(stock.counts[GUN] == 0);
        CHECK(stock.counts[ROPE] == 5);
    }

    SECTION("the shares and both showers survive a save and change the checksum") {
        auto& gate = match.state.round_gate;
        gate.showers[0] = {.started = true, .left = 3, .timer_ms = 80};
        gate.showers[1] = {.started = true, .left = 2, .timer_ms = 120};
        const auto saved = write_state(match.state);
        const auto checksum = match_checksum(match.state);
        ++weapon_counts(match.state, 2)[GUN];
        CHECK(match_checksum(match.state) != checksum);
        --weapon_counts(match.state, 2)[GUN];
        ++gate.showers[1].timer_ms;
        CHECK(match_checksum(match.state) != checksum);
        REQUIRE_FALSE(reload(match.state, saved).has_value());
        CHECK(match.state.round_gate == saved.round_gate);
        CHECK(match_checksum(match.state) == checksum);
    }
}

TEST_CASE("a weapon freed at a team's turn is announced when any ally in the round holds it",
          "[simultaneous turns][round gate]") {
    // How often the round's opening says that weapons are free.
    const auto announcements = [](std::int32_t delay, std::int32_t shots) {
        TestMatch match = online_match({1, 1, 1});
        match.set_alliance(2, 0);
        constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
        auto& stock = match.state.data.teams.inventories[0];
        stock.counts[GUN] = shots;
        stock.flags[GUN] = delay;
        match.state.data.alliance_turns[0] = 1;
        open_round_for_all(match);
        // Each ally's turn takes one off the delay, the second team's last. A
        // lone Handgun is the first team's.
        REQUIRE(stock.flags[GUN] == delay - 2);
        REQUIRE(weapon_counts(match.state, 1)[GUN] == shots);
        REQUIRE(weapon_counts(match.state, 2)[GUN] == 0);
        return std::ranges::count(match.events.told<LineQueued>(), WEAPONS_FREED_LIST,
                                  [](const LineQueued& line) { return line.text.id; });
    };
    CHECK(announcements(2, 1) == 1);
    CHECK(announcements(2, 0) == 0);
    CHECK(announcements(3, 1) == 0);
}

TEST_CASE("two alliances in a round each divide and pool their own shots", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1, 1, 1});
    match.set_alliance(2, 0);
    match.set_alliance(4, 2);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    auto& inventories = match.state.data.teams.inventories;
    inventories[0].counts[GUN] = 3;
    inventories[2].counts[GUN] = 5;
    wait_for_round(match.manager(), match.state);
    tell(match, open_round(ALL_ROUND_TEAMS));
    update(match);
    CHECK(weapon_counts(match.state, 1)[GUN] == 2);
    CHECK(weapon_counts(match.state, 2)[GUN] == 1);
    CHECK(weapon_counts(match.state, 3)[GUN] == 3);
    CHECK(weapon_counts(match.state, 4)[GUN] == 2);
    CHECK(alliance_stock(match.state, 0)[GUN] == 3);
    CHECK(alliance_stock(match.state, 2)[GUN] == 5);
    REQUIRE(reserve_simultaneous_ammo(match.state, 4, Weapon::HANDGUN, false));
    on_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_simultaneous_turns(manager, delivery); });
    CHECK(inventories[0].counts[GUN] == 3);
    CHECK(inventories[2].counts[GUN] == 4);
}

TEST_CASE("a player's second team of one colour leaves the round's shots to the first",
          "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1, 1});
    match.set_alliance(2, 0);
    give_team(match, 2, 0);
    match.state.settings.utilities_stack = true;
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    constexpr auto ROPE = static_cast<std::size_t>(Weapon::NINJA_ROPE);
    constexpr auto BOMB = static_cast<std::size_t>(Weapon::GRENADE);
    constexpr auto DAMAGE = static_cast<std::size_t>(Weapon::DAMAGEX2);
    constexpr int ROUNDS = 4;
    auto& stock = match.state.data.teams.inventories[0];
    stock.counts[GUN] = 1;
    stock.counts[ROPE] = 5;
    stock.counts[BOMB] = -1;
    stock.counts[DAMAGE] = ROUNDS;
    for (int round = 0; round < ROUNDS; ++round) {
        CAPTURE(round);
        open_round_for_all(match);
        REQUIRE(round_team(match.state, 0) == 1u);
        REQUIRE(simultaneous_plays(match.state, 2));
        // The team that plays has all its alliance holds, every round.
        CHECK(weapon_counts(match.state, 1)[GUN] == 1);
        CHECK(weapon_counts(match.state, 1)[ROPE] == 5);
        CHECK(weapon_counts(match.state, 1)[BOMB] == -1);
        // The other's turn starts with nothing to use, the utilities that
        // work by themselves included.
        CHECK(weapon_counts(match.state, 2)[GUN] == 0);
        CHECK(weapon_counts(match.state, 2)[ROPE] == 0);
        CHECK(weapon_counts(match.state, 2)[BOMB] == 0);
        CHECK(weapon_counts(match.state, 2)[DAMAGE] == 0);
        CHECK(alliance_stock(match.state, 0)[ROPE] == 5);
        update(match);
        CHECK(weapon_counts(match.state, 1)[DAMAGE] == ROUNDS - round - 1);
        end_round(match);
        CHECK(stock.counts[GUN] == 1);
        CHECK(stock.counts[ROPE] == 5);
        CHECK(stock.counts[BOMB] == -1);
        CHECK(stock.counts[DAMAGE] == ROUNDS - round - 1);
    }
}

TEST_CASE("allies divide a round's shots among the teams that play it", "[simultaneous turns][round gate]") {
    // Teams 1 and 3 are one player's, team 2 an ally's, team 4 the opponent's.
    TestMatch match = online_match({1, 1, 1, 1});
    match.set_alliance(2, 0);
    match.set_alliance(3, 0);
    give_team(match, 3, 0);
    give_team(match, 4, 2);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    constexpr auto ROPE = static_cast<std::size_t>(Weapon::NINJA_ROPE);
    auto& stock = match.state.data.teams.inventories[0];
    stock.counts[GUN] = 1;
    stock.counts[ROPE] = 5;

    open_round_for_all(match);
    CHECK(weapon_counts(match.state, 1)[GUN] == 1);
    CHECK(weapon_counts(match.state, 1)[ROPE] == 3);
    CHECK(weapon_counts(match.state, 2)[GUN] == 0);
    CHECK(weapon_counts(match.state, 2)[ROPE] == 2);
    CHECK(weapon_counts(match.state, 3)[GUN] == 0);
    CHECK(weapon_counts(match.state, 3)[ROPE] == 0);
    CHECK_FALSE(match.state.round_gate.shares[3].has_value());
    end_round(match);

    // The spare shot goes round the two that play.
    open_round_for_all(match);
    CHECK(weapon_counts(match.state, 1)[GUN] == 0);
    CHECK(weapon_counts(match.state, 1)[ROPE] == 2);
    CHECK(weapon_counts(match.state, 2)[GUN] == 1);
    CHECK(weapon_counts(match.state, 2)[ROPE] == 3);
    CHECK(weapon_counts(match.state, 3)[ROPE] == 0);
    end_round(match);

    // Once the player's first team is out, the second plays in its place.
    match.state.data.teams.teams[0].eliminated = 1;
    open_round_for_all(match);
    REQUIRE(round_team(match.state, 0) == 3u);
    REQUIRE(simultaneous_plays(match.state, 3));
    CHECK_FALSE(match.state.round_gate.shares[0].has_value());
    CHECK(weapon_counts(match.state, 2)[GUN] == 1);
    CHECK(weapon_counts(match.state, 2)[ROPE] == 3);
    CHECK(weapon_counts(match.state, 3)[GUN] == 0);
    CHECK(weapon_counts(match.state, 3)[ROPE] == 2);
    end_round(match);
    CHECK(stock.counts[GUN] == 1);
    CHECK(stock.counts[ROPE] == 5);
}

TEST_CASE("an alliance with no team in a round keeps its shots together", "[simultaneous turns][round gate]") {
    // One player has a team of one colour and two of another.
    TestMatch match = online_match({1, 1, 1, 1});
    match.set_alliance(3, 1);
    give_team(match, 2, 0);
    give_team(match, 3, 0);
    give_team(match, 4, 1);
    constexpr auto GUN = static_cast<std::size_t>(Weapon::HANDGUN);
    auto& stock = match.state.data.teams.inventories[1];
    stock.counts[GUN] = 3;
    open_round_for_all(match);
    REQUIRE(round_team(match.state, 0) == 1u);
    CHECK_FALSE(match.state.round_gate.shares[1].has_value());
    CHECK_FALSE(match.state.round_gate.shares[2].has_value());
    CHECK(stock.counts[GUN] == 3);
    CHECK(weapon_counts(match.state, 2)[GUN] == 3);
    end_round(match);
    CHECK(stock.counts[GUN] == 3);
}

TEST_CASE("a saved online match comes back at its gate", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1});
    update(match);
    REQUIRE(round_waiting(match.state));
    const StateImage saved = write_state(match.state);
    const std::uint32_t checksum = match_checksum(match.state);
    tell(match, open_round(0x01));
    REQUIRE_FALSE(reload(match.state, saved).has_value());
    CHECK(round_waiting(match.state));
    CHECK(match.state.round_gate.teams == 0);
    CHECK(match_checksum(match.state) == checksum);
}

TEST_CASE("saved matches are the same only with the same gate, shots and turns", "[simultaneous turns][round gate]") {
    TestMatch match = online_match({1, 1});
    update(match);
    const StateImage waiting = write_state(match.state);
    CHECK(write_state(match.state) == waiting);

    TestMatch opening = match;
    opening.state.round_gate.phase = RoundGatePhase::OPENING;
    CHECK_FALSE(write_state(opening.state) == waiting);

    TestMatch shooting = match;
    start_immediate_shot(shooting.state, 1, 1);
    // The worm's count of shots is in the stream; the shot itself is not.
    --shooting.state.data.teams.teams[0].worms[0].shots_fired;
    const StateImage shot = write_state(shooting.state);
    CHECK_FALSE(shot == waiting);
    CHECK(write_state(shooting.state) == shot);
    const auto same_after = [&shot](const auto& change) {
        StateImage other = shot;
        change(other.immediate_shots.turns.at(0));
        return other == shot;
    };
    CHECK(same_after([](ImmediateShotTurn&) {}));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { ++turn.team; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { ++turn.worm; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { turn.closed = !turn.closed; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { ++turn.damage; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { ++turn.kills; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { ++turn.shots.at(0).id; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { turn.shots.at(0).hit = !turn.shots.at(0).hit; }));
    CHECK_FALSE(same_after([](ImmediateShotTurn& turn) { turn.shots.at(0).objects.push_back(NO_OBJECT); }));

    TestMatch playing = match;
    enable_simultaneous_turns(playing.state);
    playing.state.simultaneous_turns.value().teams[1].fired = 1;
    CHECK_FALSE(write_state(playing.state) == waiting);
}
