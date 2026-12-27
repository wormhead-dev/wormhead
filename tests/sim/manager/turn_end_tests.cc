// SPDX-License-Identifier: GPL-3.0-or-later
// A turn's end and the round's (turn_end.cc): the teardown, the round's end
// test, the instant replay's request, the alliances that surrender, the
// damage shown, the dead worm blown up and the speech that follows a turn.
#include <manager/manager_update.hh>
#include <manager/standings.hh>
#include <manager/turn.hh>
#include <match/send.hh>
#include <weapons/weapon_settings.hh>
#include <worms/worm.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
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

// Runs f(manager, delivery) as the manager's handler would.
template <typename F>
void as_manager(TestMatch& match, const F& f) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            f(object, delivery);
        }
    });
}

void end(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_turn(manager, delivery); });
}

bool over(TestMatch& match) { return round_over(match.manager(), match.state); }

void request(TestMatch& match) { request_replay(match.manager(), match.state); }

std::int32_t surrender_lost(TestMatch& match) {
    std::int32_t total = 0;
    as_manager(match,
               [&](Manager& manager, MatchDelivery& delivery) { total = surrender_lost_alliances(manager, delivery); });
    return total;
}

std::int32_t surrender_unprotected(TestMatch& match) {
    std::int32_t total = 0;
    as_manager(match, [&](Manager& manager, MatchDelivery& delivery) {
        total = surrender_unprotected_alliances(manager, delivery);
    });
    return total;
}

void blow_up(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { blow_up_dead_worm(manager, delivery); });
}

bool say_queued(TestMatch& match) {
    bool said = false;
    as_manager(match,
               [&](Manager& manager, MatchDelivery& delivery) { said = say_queued_reaction(manager, delivery); });
    return said;
}

bool react(TestMatch& match) {
    bool said = false;
    as_manager(match, [&](Manager& manager, MatchDelivery& delivery) { said = react_to_turn(manager, delivery); });
    return said;
}

bool announce(TestMatch& match) {
    bool said = false;
    as_manager(match,
               [&](Manager& manager, MatchDelivery& delivery) { said = announce_standing_team(manager, delivery); });
    return said;
}

// Five teams of one worm, each its own alliance, for the missions' rules:
// team 1 a player's, team 2 the computer's, team 3 beaten, team 4 out and
// team 5 a passive team with a player.
TestMatch mission_match(WinCondition win_condition) {
    TestMatch match({1, 1, 1, 1, 1});
    Settings& settings = match.state.settings;
    settings.win_condition = win_condition;
    settings.roster[1].player = -1;
    settings.roster[4].passive = 1;
    match.record(3, 1).health = 0;
    match.state.data.teams.teams[3].eliminated = 1;
    return match;
}

// Team 1's turn, whose snapshot is from frame 100, on frame 600. The scheme
// asks for the replay from one kill or 50 damage.
TestMatch replay_match() {
    TestMatch match({1, 1});
    MatchState& state = match.state;
    state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    state.settings.replay_kills = 1;
    state.settings.replay_damage = 50;
    state.data.frame.frame = 600;
    state.transient.sync.snapshot_taken = 1;
    state.transient.sync.snapshot_frame = 100;
    match.manager().turn.last_team = 1;
    return match;
}

bool replay_requested(const TestMatch& match) {
    const TurnSync& sync = match.state.transient.sync;
    return sync.replay_requested == 1 && sync.snapshot_taken == 0;
}

}  // namespace

TEST_CASE("a turn's end tells the team and clears the turn", "[turn end]") {
    TestMatch match({1, 1});
    // Logic version 80, where message WORM_TURN_OVER also clears the worms' poison marks.
    match.state.settings.logic_version = 80;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.team = 1;
    turn.worm = 1;
    turn.retreat_expired = 1;
    turn.retreat_active = 1;
    turn.retreat_time_ms = 500;
    turn.worm_turn_ended = 1;
    turn.crate_shower_left = 3;
    turn.timer_target = 0x10000;
    match.state.data.frame.turn_team = 1;
    Team& team = match.team(1);
    Worm& worm = match.worm(1, 1);
    team.block.has_turn = 1;
    worm.block.has_turn = 1;
    worm.block.poisoned_by = 3;
    worm.block.charge_suspended = 1;
    end(match);
    CHECK(turn.team == 0u);
    CHECK(turn.worm == 0u);
    CHECK(turn.retreat_expired == 0u);
    CHECK(turn.retreat_active == 0u);
    CHECK(turn.retreat_time_ms == 0u);
    CHECK(turn.worm_turn_ended == 0u);
    CHECK(turn.crate_shower_left == 0u);
    CHECK(turn.timer_target == 0u);
    CHECK(match.state.data.frame.turn_team == 0u);
    // Message TURN_ENDS ended the team's turn and its worm's, and the team held the
    // physics for 100 frames.
    CHECK(team.block.has_turn == 0);
    CHECK(worm.block.has_turn == 0u);
    CHECK(match.state.data.frame.physics_countdown == 100);
    // Message WORM_TURN_OVER cleared the poison marks, RETREAT_ENDS the worm's held charge.
    CHECK(worm.block.poisoned_by == 0u);
    CHECK(worm.block.charge_suspended == 0u);
    // The round goes on.
    CHECK(match.state.data.random.game_state == GameState::PLAYING);
}

TEST_CASE("a scheme whose round ends with the turn ends the round at the turn's end", "[turn end]") {
    TestMatch match({1});
    match.state.settings.round_ends_with_turn = true;
    match.manager().turn.team = 1;
    match.manager().turn.worm = 1;
    end(match);
    CHECK(match.state.data.random.game_state == GameState::OVER);
}

TEST_CASE("a game state other than play ends the round", "[turn end]") {
    TestMatch match({1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    CHECK_FALSE(over(match));
    match.state.data.random.game_state = GameState::FAULT;
    CHECK(over(match));
}

TEST_CASE("without a team draw after the delay the round ends once its time is out between turns", "[turn end]") {
    TestMatch match({1, 1});
    Settings& settings = match.state.settings;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    ManagerTurnBlock& turn = match.manager().turn;
    CHECK_FALSE(over(match));
    settings.no_team_draw_after_delay = true;
    turn.round_time_left_ms = 1000;
    CHECK_FALSE(over(match));
    turn.round_time_left_ms = 0;
    CHECK(over(match));
    // A turn still running is played out first.
    turn.team = 1;
    CHECK_FALSE(over(match));
}

TEST_CASE("the last alliance standing wins the round", "[turn end]") {
    TestMatch match({1, 1, 1});
    match.set_alliance(2, 0);
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.alliance_count = 2;
    CHECK_FALSE(over(match));
    // Team 3 is beaten; alliance 0 stands alone.
    match.record(3, 1).health = 0;
    CHECK(over(match));
}

TEST_CASE("a match of a single alliance ends once it is gone, from logic version 52", "[turn end]") {
    TestMatch match({1, 1});
    match.set_alliance(2, 0);
    Settings& settings = match.state.settings;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    settings.alliance_count = 1;
    CHECK_FALSE(over(match));
    // Before it, one alliance standing is the last one.
    settings.logic_version = 51;
    CHECK(over(match));
    settings.logic_version = 52;
    match.state.data.teams.teams[0].eliminated = 1;
    match.state.data.teams.teams[1].eliminated = 1;
    CHECK(over(match));
}

TEST_CASE("under the missions' rule 2 the round ends once the players' alliances or the others' are gone",
          "[turn end]") {
    TestMatch match = mission_match(WinCondition::PLAYERS_VS_COMPUTER);
    auto& teams = match.state.data.teams.teams;
    CHECK_FALSE(over(match));
    teams[1].eliminated = 1;
    CHECK(over(match));
    teams[1].eliminated = 0;
    teams[0].eliminated = 1;
    // The passive team with a player keeps the players' side standing.
    CHECK_FALSE(over(match));
    teams[4].eliminated = 1;
    CHECK(over(match));
}

TEST_CASE("under the missions' rule 3 the round ends once the players' alliances are gone", "[turn end]") {
    TestMatch match = mission_match(WinCondition::PLAYERS_SURVIVE);
    auto& teams = match.state.data.teams.teams;
    CHECK_FALSE(over(match));
    teams[0].eliminated = 1;
    CHECK_FALSE(over(match));
    teams[4].eliminated = 1;
    CHECK(over(match));
}

TEST_CASE("a scheme without a known win condition ends the round at once", "[turn end]") {
    // Neither 0 nor 4 is a win condition.
    for (const auto win_condition : {static_cast<WinCondition>(0), static_cast<WinCondition>(4)}) {
        TestMatch match({1, 1});
        match.state.settings.win_condition = win_condition;
        CHECK(over(match));
    }
}

TEST_CASE("an alliance stands while one of its teams is in play with health", "[turn end]") {
    TestMatch match({1, 1, 1});
    match.set_alliance(2, 0);
    CHECK(standing_alliances(match.state) == 2);
    match.state.data.teams.teams[0].eliminated = 1;
    CHECK(standing_alliances(match.state) == 2);
    match.record(2, 1).health = 0;
    CHECK(standing_alliances(match.state) == 1);
    // Only the first six alliance numbers are counted.
    match.set_alliance(3, 6);
    CHECK(standing_alliances(match.state) == 0);
}

TEST_CASE("a turn's kills or damage ask for its instant replay", "[turn end]") {
    TestMatch kills = replay_match();
    kills.state.data.teams.turn_kills = 1;
    request(kills);
    CHECK(replay_requested(kills));

    TestMatch damage = replay_match();
    damage.state.data.teams.teams[0].previous_alliance_group = 50;  // the turn's damage
    request(damage);
    CHECK(replay_requested(damage));

    TestMatch neither = replay_match();
    neither.state.data.teams.teams[0].previous_alliance_group = 49;
    request(neither);
    CHECK_FALSE(replay_requested(neither));
    CHECK(neither.state.transient.sync.snapshot_taken == 1u);
}

TEST_CASE("an instant replay is asked for within 1000 frames of its snapshot", "[turn end]") {
    for (const auto& [frame, asked] : {std::pair{1100u, true}, std::pair{1101u, false}}) {
        TestMatch match = replay_match();
        match.state.data.teams.turn_kills = 1;
        match.state.data.frame.frame = frame;
        request(match);
        CHECK(replay_requested(match) == asked);
    }
}

TEST_CASE("no instant replay is asked for during one, without a snapshot, between turns or online", "[turn end]") {
    TestMatch playing = replay_match();
    playing.state.transient.sync.replaying = 1;
    TestMatch unsnapped = replay_match();
    unsnapped.state.transient.sync.snapshot_taken = 0;
    TestMatch between = replay_match();
    between.manager().turn.last_team = 0;
    // A match over a network has none.
    TestMatch online = replay_match();
    online.state.setup.network = true;

    for (TestMatch* match : {&playing, &unsnapped, &between, &online}) {
        match->state.data.teams.turn_kills = 1;
        request(*match);
        CHECK(match->state.transient.sync.replay_requested == 0u);
    }
}

TEST_CASE("a wish for the instant replay asks for it however long ago its snapshot was", "[turn end]") {
    // A little damage...
    TestMatch damage = replay_match();
    damage.state.data.teams.teams[0].previous_alliance_group = 10;
    damage.state.transient.replay_wanted = 1;
    damage.state.data.frame.frame = 5000;
    request(damage);
    CHECK(replay_requested(damage));
    CHECK(damage.state.transient.replay_wanted == 0u);

    // ...or kills enough.
    TestMatch kills = replay_match();
    kills.state.data.teams.turn_kills = 1;
    kills.state.transient.replay_wanted = 1;
    kills.state.data.frame.frame = 5000;
    request(kills);
    CHECK(replay_requested(kills));
}

TEST_CASE("a turn without damage asks for no instant replay, even with a wish", "[turn end]") {
    TestMatch match = replay_match();
    match.state.transient.replay_wanted = 1;
    request(match);
    CHECK_FALSE(replay_requested(match));
    CHECK(match.state.transient.replay_wanted == 1u);
}

TEST_CASE("at the round's end a little damage asks for the instant replay when the scheme counts few kills",
          "[turn end]") {
    TestMatch match = replay_match();
    match.state.data.teams.teams[0].previous_alliance_group = 10;
    match.state.data.random.game_state = GameState::OVER;
    request(match);
    CHECK(replay_requested(match));

    TestMatch many_kills = replay_match();
    many_kills.state.settings.replay_kills = 20;
    many_kills.state.data.teams.teams[0].previous_alliance_group = 10;
    many_kills.state.data.random.game_state = GameState::OVER;
    request(many_kills);
    CHECK_FALSE(replay_requested(many_kills));

    TestMatch going_on = replay_match();
    going_on.state.data.teams.teams[0].previous_alliance_group = 10;
    request(going_on);
    CHECK_FALSE(replay_requested(going_on));
}

TEST_CASE("the teams of an alliance whose must-survive worm died surrender", "[turn end]") {
    // Teams 1 and 2 are alliance 0, and team 2's worm had to survive. Team
    // 3's second worm is dead too, but nothing hangs on it.
    TestMatch match({1, 1, 2});
    match.set_alliance(2, 0);
    match.state.settings.roster[1].must_survive[0] = 1;
    match.record(2, 1).health = 0;
    match.record(3, 2).health = 0;
    const auto& teams = match.state.data.teams.teams;
    // Team 1 surrenders (message SURRENDER puts it out); team 2 has no health left
    // to surrender with.
    CHECK(surrender_lost(match) == 1);
    CHECK(teams[0].eliminated == 1u);
    CHECK(teams[1].eliminated == 0u);
    CHECK(teams[2].eliminated == 0u);
    // Once out, team 1 does not surrender again.
    CHECK(surrender_lost(match) == 0);
}

TEST_CASE("a team whose pending damage takes all the health it has left does not surrender", "[turn end]") {
    TestMatch match({2});
    match.state.settings.roster[0].must_survive[0] = 1;
    match.record(1, 1).health = 0;
    match.record(1, 2).health = 30;
    match.record(1, 2).pending_damage = 30;
    CHECK(surrender_lost(match) == 0);
    CHECK(match.state.data.teams.teams[0].eliminated == 0u);
    match.record(1, 2).pending_damage = 29;
    CHECK(surrender_lost(match) == 1);
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
}

TEST_CASE("an alliance whose passive team is out surrenders its other teams", "[turn end]") {
    // Teams 1, 2 and 3 are alliance 0, team 3 passive; team 4 stands alone.
    TestMatch match({1, 1, 1, 1});
    match.set_alliance(2, 0);
    match.set_alliance(3, 0);
    match.state.settings.roster[2].passive = 1;
    auto& teams = match.state.data.teams.teams;
    SECTION("the passive team is out") { teams[2].eliminated = 1; }
    SECTION("the passive team has no worms") { teams[2].worm_count = 0; }
    SECTION("the passive team has no health") { match.record(3, 1).health = 0; }
    // Teams 1 and 2 surrender; the passive team has no health to.
    CHECK(surrender_unprotected(match) == 2);
    CHECK(teams[0].eliminated == 1u);
    CHECK(teams[1].eliminated == 1u);
    CHECK(teams[3].eliminated == 0u);
}

TEST_CASE("in a last-alliance match a passive team none of whose active allies stands surrenders", "[turn end]") {
    // Alliance 0: team 1 passive, team 2 out, team 3 without worms, team 4
    // without health and team 5 standing. Team 6 is alliance 5.
    TestMatch match({1, 1, 1, 1, 1, 1});

    for (std::uint32_t team = 2; team <= 5; ++team) {
        match.set_alliance(team, 0);
    }

    match.state.settings.roster[0].passive = 1;
    auto& teams = match.state.data.teams.teams;
    teams[1].eliminated = 1;
    teams[2].worm_count = 0;
    match.record(4, 1).health = 0;
    // Only under the last alliance's rule, and only while no ally stands.
    CHECK(surrender_unprotected(match) == 0);
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    CHECK(surrender_unprotected(match) == 0);
    match.record(5, 1).health = 0;
    // The passive team surrenders; its allies then find it out, but have no
    // health to surrender with.
    CHECK(surrender_unprotected(match) == 1);
    CHECK(teams[0].eliminated == 1u);
    CHECK(teams[5].eliminated == 0u);
}

TEST_CASE("the turn's damage shows, and a dead worm's is dropped", "[turn end]") {
    TestMatch match({2, 1});
    Manager& manager = match.manager();
    // The loop stops at the sixth team whatever the manager's count says.
    manager.frame.team_count = 7;
    match.record(1, 1).pending_damage = 10;
    match.record(1, 1).control_state = WormState::DEAD;
    match.record(1, 2).pending_damage = 5;
    match.worm(1, 2).block.damage_taken = 5;
    match.record(2, 1).pending_damage = 7;
    as_manager(match, [](Manager& manager_object, MatchDelivery& delivery) { show_damage(manager_object, delivery); });
    CHECK(match.record(1, 1).pending_damage == 0u);
    // Worm 1.2 showed its figure (message SHOW_DAMAGE); worm 2.1 had none to show and
    // keeps its damage.
    CHECK(match.record(1, 2).pending_damage == 0u);
    CHECK(match.worm(1, 2).block.health_popup_active == 1);
    CHECK(match.record(2, 1).pending_damage == 7u);
    // The manager heard message SHOW_DAMAGE too: the turn's end has been reacted to.
    CHECK(manager.turn.reacted == 1u);
}

TEST_CASE("the dead worm furthest left blows up", "[turn end]") {
    // Worm 1.1, the furthest left, is dead already. Of the worms without
    // health, 1.3 stands at x 190, 2.1 at 50 and 2.2 at 260.
    TestMatch match({3, 2});
    match.manager().frame.team_count = 7;
    match.record(1, 1).health = 0;
    match.record(1, 1).control_state = WormState::DEAD;
    match.worm(1, 1).entity.block.x = Fixed::from_int(10);
    match.record(1, 3).health = 0;
    match.record(2, 1).health = 0;
    match.record(2, 2).health = 0;
    match.worm(2, 1).entity.block.x = Fixed::from_int(50);
    blow_up(match);
    // Message COLLAPSE.
    CHECK(match.worm(2, 1).block.landing_kind == LandingKind::FALLEN);
    CHECK(match.worm(1, 1).block.landing_kind == LandingKind::NONE);
    CHECK(match.worm(1, 3).block.landing_kind == LandingKind::NONE);
    CHECK(match.worm(2, 2).block.landing_kind == LandingKind::NONE);
}

TEST_CASE("a worm without health and without an object is passed over", "[turn end]") {
    TestMatch match({2});
    match.manager().frame.team_count = 1;
    match.record(1, 1).health = 0;
    match.state.objects.remove(match.worm_id(1, 1));
    blow_up(match);
    CHECK(match.worm(1, 2).block.landing_kind == LandingKind::NONE);
    match.record(1, 2).health = 0;
    blow_up(match);
    CHECK(match.worm(1, 2).block.landing_kind == LandingKind::FALLEN);
}

TEST_CASE("a worm's queued reaction is said once at its turn's end", "[turn end]") {
    TestMatch match({1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.last_team = 1;
    turn.last_worm = 1;
    match.record(1, 1).queued_reactions = 3;
    CHECK(say_queued(match));
    CHECK(match.record(1, 1).queued_reactions == 0u);
    // A draw picks the line, which joins the board.
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
    CHECK_FALSE(say_queued(match));
    CHECK(match.state.transient.lines.head == 1u);
}

TEST_CASE("past thirteen queued reactions a worm says the last of the lines", "[turn end]") {
    TestMatch match({1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.last_team = 1;
    turn.last_worm = 1;
    match.record(1, 1).queued_reactions = 20;
    // Which line is drawing; it is said like any other.
    CHECK(say_queued(match));
    CHECK(match.record(1, 1).queued_reactions == 0u);
    CHECK(match.state.transient.lines.head == 1u);
}

TEST_CASE("between turns no worm's reaction is said", "[turn end]") {
    TestMatch match({1});
    match.record(1, 1).queued_reactions = 3;
    CHECK_FALSE(say_queued(match));
    CHECK(match.record(1, 1).queued_reactions == 3u);
    CHECK(match.state.transient.lines.head == 0u);
}

TEST_CASE("a quiet turn's end says nothing and clears the turn's statistics", "[turn end]") {
    TestMatch match({1, 1});
    match.state.data.teams.teams[1].eliminated = 1;
    ManagerTurnBlock& turn = match.manager().turn;
    // Nothing worth a word: the teams named are out, and no team is shown.
    turn.kills = 3;
    turn.highest_damage = 30;
    turn.ally_kill_team = 2;
    turn.killed_by_team = 2;
    turn.worm_died = 1;
    turn.reacted = 1;
    turn.speech_team = 1;
    CHECK_FALSE(react(match));
    CHECK(turn.kills == 0u);
    CHECK(turn.highest_damage == 0u);
    CHECK(turn.ally_kill_team == 0u);
    CHECK(turn.killed_by_team == 0u);
    CHECK(turn.worm_died == 0u);
    // What has been said, and for whom, stays.
    CHECK(turn.reacted == 1u);
    CHECK(turn.speech_team == 1u);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("the shooter's statistics count its shot, a miss and the turn's records", "[turn end]") {
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    WormRecord& shooter = match.record(1, 1);
    shooter.most_kills_in_a_turn = 1;
    shooter.most_damage_in_a_turn = 30;
    turn.last_team = 1;
    turn.last_worm = 1;
    turn.fired = 1;
    turn.kills = 2;
    // A miss, with nobody to speak for: nothing is said.
    CHECK_FALSE(react(match));
    CHECK(shooter.shots_fired == 1u);
    CHECK(shooter.shots_missed == 1u);
    CHECK(shooter.most_kills_in_a_turn == 2);
    CHECK(shooter.most_damage_in_a_turn == 30);
    // A hit beats the damage record but not the kills one.
    turn.fired = 1;
    turn.kills = 1;
    turn.damage_dealt = 40;
    turn.reacted = 1;
    CHECK_FALSE(react(match));
    CHECK(shooter.shots_fired == 2u);
    CHECK(shooter.shots_missed == 1u);
    CHECK(shooter.most_kills_in_a_turn == 2);
    CHECK(shooter.most_damage_in_a_turn == 40);
    // Without a shot the statistics stay.
    turn.damage_dealt = 50;
    CHECK_FALSE(react(match));
    CHECK(shooter.shots_fired == 2u);
    CHECK(shooter.most_damage_in_a_turn == 40);
}

TEST_CASE("a worm that hit its own team draws a line when its shot ended the turn", "[turn end]") {
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.self_kill_team = 1;
    turn.shot_ended_turn = 1;
    CHECK(react(match));
    CHECK(turn.self_kill_team == 0u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("a hit on its own team draws nothing more when the shot did not end the turn or the team is beaten",
          "[turn end]") {
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.self_kill_team = 1;
    turn.shot_ended_turn = 1;
    SECTION("the shot did not end the turn") { turn.shot_ended_turn = 0; }
    SECTION("the team is out") { match.state.data.teams.teams[0].eliminated = 1; }
    SECTION("the team has no health") { match.record(1, 1).health = 0; }
    CHECK(react(match));
    CHECK(turn.self_kill_team == 0u);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("damage dealt is reacted to once, for the team the turn speaks for", "[turn end]") {
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.damage_dealt = 10;
    turn.speech_team = 1;
    CHECK(react(match));
    CHECK(turn.reacted == 1u);
    CHECK(turn.damage_dealt == 0u);
    CHECK(match.state.data.random.match_random == 0u);

    TestMatch silent({1, 1});
    silent.manager().turn.damage_dealt = 10;
    CHECK_FALSE(react(silent));
    CHECK(silent.manager().turn.reacted == 0u);
}

TEST_CASE("an ally's death, a status band, a killer still standing or a shown team is reacted to", "[turn end]") {
    // Team 2, which each event names, stands.
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    SECTION("an ally killed") { turn.ally_kill_team = 2; }
    SECTION("a status band") { turn.status_teams[2] = 2; }
    SECTION("the killing team") { turn.killed_by_team = 2; }
    SECTION("a team shown by message WORM_DIED") {
        turn.worm_died = 1;
        turn.last_team = 1;
        turn.last_worm = 1;
    }

    CHECK(react(match));
    CHECK(turn.ally_kill_team == 0u);
    CHECK(turn.status_teams[2] == 0u);
    CHECK(turn.killed_by_team == 0u);
    CHECK(turn.worm_died == 0u);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("the most damaged team still standing draws a line", "[turn end]") {
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.reacted = 1;
    turn.damage_dealt = 10;
    turn.highest_damage_team = 2;
    CHECK(react(match));
    CHECK(turn.highest_damage_team == 0u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));

    // A beaten team draws none.
    TestMatch beaten({1, 1});
    beaten.record(2, 1).health = 0;
    ManagerTurnBlock& beaten_turn = beaten.manager().turn;
    beaten_turn.reacted = 1;
    beaten_turn.damage_dealt = 10;
    beaten_turn.highest_damage_team = 2;
    CHECK_FALSE(react(beaten));
    CHECK(beaten.state.data.random.match_random == 0u);
}

TEST_CASE("a shot that missed draws a line for the team the turn speaks for", "[turn end]") {
    TestMatch match({1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.fired = 1;
    turn.speech_team = 1;
    CHECK(react(match));
    CHECK(turn.fired == 0u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("the round's end announces the standing teams one by one", "[turn end]") {
    // Team 2 is out and team 3 beaten.
    TestMatch match({1, 1, 1, 1});
    match.state.data.teams.teams[1].eliminated = 1;
    match.record(3, 1).health = 0;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.standing_cursor = 1;
    CHECK(announce(match));
    CHECK(turn.standing_cursor == 2u);
    // Team 1's worm celebrates (message CELEBRATE) and the team says a line.
    CHECK(match.worm(1, 1).block.celebrating == 1u);
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
    CHECK(match.state.data.frame.physics_countdown == 150);
    CHECK(announce(match));
    CHECK(turn.standing_cursor == 5u);
    CHECK(match.worm(2, 1).block.celebrating == 0u);
    CHECK(match.worm(3, 1).block.celebrating == 0u);
    CHECK(match.worm(4, 1).block.celebrating == 1u);
    // Nobody is left.
    CHECK_FALSE(announce(match));
    CHECK(turn.standing_cursor == 5u);
}

TEST_CASE("a passive team celebrates the round's end without a word", "[turn end]") {
    TestMatch match({1});
    match.state.settings.roster[0].passive = 1;
    match.manager().turn.standing_cursor = 1;
    CHECK(announce(match));
    CHECK(match.worm(1, 1).block.celebrating == 1u);
    CHECK(match.state.transient.lines.head == 0u);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("a round that ran out of time announces only the alliance on top of the panel", "[turn end]") {
    TestMatch match({1, 1});
    match.state.settings.no_team_draw_after_delay = true;
    build_standings(match.state);
    match.manager().turn.standing_cursor = 1;
    CHECK(announce(match));
    CHECK(match.worm(1, 1).block.celebrating == 1u);
    CHECK_FALSE(announce(match));
    CHECK(match.worm(2, 1).block.celebrating == 0u);
    CHECK(match.manager().turn.standing_cursor == 3u);
}

TEST_CASE("with an empty panel nobody stands when the round ran out of time", "[turn end]") {
    TestMatch match({1, 1});
    match.state.settings.no_team_draw_after_delay = true;
    match.manager().turn.standing_cursor = 1;
    CHECK_FALSE(announce(match));
    CHECK(match.worm(1, 1).block.celebrating == 0u);
    CHECK(match.manager().turn.standing_cursor == 3u);
}

TEST_CASE("Immediate credits a projectile after its shooter hands off the turn", "[turn end]") {
    WormheadTurnMode mode = WormheadTurnMode::SEQUENTIAL;
    SECTION("Sequential") {}
    SECTION("Simultaneous") { mode = WormheadTurnMode::SIMULTANEOUS; }

    testing::TestWorld match({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.fixed_wind = true;
    match.state.settings.turn_seconds = 30;
    match.state.settings.shots_keep_turn = true;
    match.state.wormhead_rules = WormheadRules{.turn_mode = mode, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    match.state.setup.map_width = 64;
    match.state.setup.side_limit = 2000;
    match.state.setup.map_right = Fixed::from_int(64);
    match.state.data.handles.free_slots[0] = 9;
    match.state.data.handles.free_slots[1] = 10;
    match.state.data.handles.free_slot_count = 2;
    match.manager().turn.scheduler_team_count = 2;
    match.manager().turn.cursors.teams[0] = 1;
    match.manager().turn.cursors.teams[1] = 2;
    match.manager().turn.cursors.alliance = 1;

    EventListener launcher{};
    launcher.keys.second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER);
    match.state.objects.add(match.root, launcher);
    // The stone is allocated before the shots and streamed after them.
    const ObjectId stone = match.add_stone(60, 3);
    match.place_worm(2, 1, 20, 20);

    const auto kind = weapon_index(Weapon::BAZOOKA);
    match.state.data.teams.inventories[0].counts[kind] = 10;
    WeaponDef& weapon = match.state.setup.weapons[kind];
    weapon.ends_turn = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.options = std::to_underlying(FiringMode::CHARGED);
    change_weapon_settings<LaunchSettings>(weapon, [](LaunchSettings& launch) {
        launch.shots.shape = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
        ShotConfig shot{};
        shot.explosion_size = 20;
        shot.speed_percent = 100;
        shot.fuse_ms = 80;
        shot.flight = Flight::BALLISTIC;
        launch.shots.first_shot = shot;
    });
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { start_turn(manager, delivery, 1); });
    REQUIRE(match.manager().turn.team == 1);

    const auto fire_at = [&](std::int32_t x, std::int32_t y) {
        match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                object.block.weapon = static_cast<std::uint32_t>(kind);
                object.block.shots = 1;
                object.block.shot_limit = 1;
                object.block.burst_shots = 1;
                object.block.burst_length = 1;
                const LaunchAim aim{.x = Fixed::from_int(x), .y = Fixed::from_int(y), .dx = {}, .dy = {}};
                REQUIRE(fire_from(object, aim, delivery));
            }
        });
    };
    fire_at(20, 20);
    fire_at(60, 60);
    REQUIRE(match.record(1, 1).shots_fired == 2);

    as_manager(match, [&](Manager&, MatchDelivery& delivery) {
        send_manager(delivery, EndTurn{.team = 1});
        if (mode == WormheadTurnMode::SIMULTANEOUS) {
            send_manager(delivery, EndTurn{.team = 2});
        }
    });
    REQUIRE(match.manager().turn.team == 0);
    match.manager().turn.water_rise_pending = 0;
    match.manager().turn.drop_pending = 0;
    match.state.data.frame.physics_countdown = 12;
    for (int frame = 0; frame < 5 && match.manager().turn.team == 0; ++frame) {
        as_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
    }
    REQUIRE(match.manager().turn.team == 2);
    CHECK(match.record(1, 1).shots_missed == 0);
    CHECK(match.record(2, 1).health == 100);

    const auto saved_checksum = match_checksum(match.state);
    const auto snapshot = write_state(match.state);
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    CHECK(match_checksum(match.state) == saved_checksum);

    std::vector<ObjectId> shots;
    for (const auto& node : match.state.objects) {
        if (std::holds_alternative<Projectile>(node.kind)) {
            shots.push_back(node.id);
        }
    }
    REQUIRE(shots.size() == 2);
    CHECK(shots.front() == stone);
    for (int frame = 0; frame < 10; ++frame) {
        for (const ObjectId shot : shots) {
            match.deliver(shot, Message{.id = MessageId::FRAME});
        }
    }
    REQUIRE(match.state.objects.at(shots[0]).removed);
    REQUIRE(match.state.objects.at(shots[1]).removed);
    step(match.state, {});
    CHECK(match.record(2, 1).health == 80);
    CHECK(match.record(2, 1).damage_received == 20);
    CHECK(match.record(2, 1).killer_team == 1);
    CHECK(match.record(2, 1).killer_slot == 1);
    CHECK(match.record(1, 1).damage_to_enemies == 20);
    CHECK(match.record(2, 1).damage_to_allies == 0);
    CHECK(match.record(1, 1).shots_fired == 2);
    CHECK(match.record(1, 1).shots_missed == 1);
    CHECK(match.record(1, 1).most_damage_in_a_turn == 20);
}

TEST_CASE("Immediate credits a Prod's impact after the turn ends", "[turn end]") {
    const bool water = GENERATE(false, true);
    CAPTURE(water);
    WormheadTurnMode mode = WormheadTurnMode::SEQUENTIAL;
    SECTION("Sequential") {}
    SECTION("Simultaneous") { mode = WormheadTurnMode::SIMULTANEOUS; }

    testing::TestWorld match({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    match.state.settings.fixed_wind = true;
    match.state.settings.turn_seconds = 30;
    match.state.settings.fall_damage = 18;
    match.state.settings.gravity = Fixed::ONE_RAW;
    match.state.wormhead_rules = WormheadRules{.turn_mode = mode, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    match.state.setup.map_width = 256;
    match.state.setup.map_height = 256;
    match.state.setup.side_limit = 2000;
    match.state.setup.map_right = Fixed::from_int(256);
    match.state.landscape.mask = testing::empty_mask(256, 256);
    match.solid(19, 81, 22, 82);
    if (!water) {
        match.solid(0, 180, 256, 181);
    }
    match.state.world.water.gravity = Fixed::ONE_RAW;
    match.state.data.frame.water_level = water ? 140 : 900;
    match.state.world.water.water_level = match.state.data.frame.water_level;
    match.manager().frame.water_rise_progress = -1;
    match.state.data.frame.gravity_percent = 100;
    match.manager().turn.scheduler_team_count = 2;
    match.manager().turn.cursors.teams[0] = 1;
    match.manager().turn.cursors.teams[1] = 2;
    match.manager().turn.cursors.alliance = 1;
    match.place_worm(1, 1, 20, 80).gravity_scale = Fixed::from_int(1);
    EntityBlock& victim = match.place_worm(2, 1, 26, 80);
    victim.gravity_scale = Fixed::from_int(1);
    victim.air_resistance = Fixed::from_int(1);

    const auto kind = weapon_index(Weapon::PROD);
    match.state.data.teams.inventories[0].counts[kind] = 1;
    WeaponDef& weapon = match.state.setup.weapons[kind];
    weapon.ends_turn = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::PROD);
    change_weapon_settings<ProdSettings>(weapon, [](ProdSettings& prod) { prod.strength = 120; });

    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { start_turn(manager, delivery, 1); });
    match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            object.block.weapon = static_cast<std::uint32_t>(kind);
            object.block.shots = 1;
            object.block.shot_limit = 1;
            object.block.burst_shots = 1;
            object.block.burst_length = 1;
            const LaunchAim aim{.x = object.entity.block.x, .y = object.entity.block.y, .dx = {}, .dy = {}};
            REQUIRE(fire_from(object, aim, delivery));
        }
    });
    REQUIRE(victim.speed_y.raw() < 0);
    REQUIRE(match.record(2, 1).health == 100);

    as_manager(match, [&](Manager&, MatchDelivery& delivery) {
        send_manager(delivery, EndTurn{.team = 1});
        if (mode == WormheadTurnMode::SIMULTANEOUS) {
            send_manager(delivery, EndTurn{.team = 2});
        }
    });
    match.manager().turn.water_rise_pending = 0;
    match.manager().turn.drop_pending = 0;
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
    REQUIRE(match.manager().turn.team == 2);
    CHECK(match.record(1, 1).shots_fired == 1);
    CHECK(match.record(1, 1).shots_missed == 0);

    const auto checksum = match_checksum(match.state);
    REQUIRE_FALSE(reload(match.state, write_state(match.state)).has_value());
    CHECK(match_checksum(match.state) == checksum);

    for (int frame = 0; frame < 60 && match.record(2, 1).health == 100; ++frame) {
        step(match.state, {});
    }
    const auto damage = static_cast<std::uint32_t>(100 - match.record(2, 1).health);
    REQUIRE(damage > 0);
    if (water) {
        CHECK(damage == 100);
        CHECK(match.record(1, 1).kills == 1u);
    } else {
        CHECK(damage < 100);
    }
    CHECK(match.record(2, 1).killer_team == 1);
    CHECK(match.record(2, 1).killer_slot == 1);
    CHECK(match.record(1, 1).damage_to_enemies == damage);
    CHECK(match.record(1, 1).shots_missed == 0);
    CHECK(match.record(1, 1).most_damage_in_a_turn == static_cast<std::int32_t>(damage));
}
