// SPDX-License-Identifier: GPL-3.0-or-later
// The round's results the engine leaves the front end
// (match/round_results.hh). The replay dataset's consecutive rounds check them
// through the next round's header (tests/match-engine/next_round_tests.cc).
#include <wh/sim/match/round_results.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

// Two teams, the second at the top of the panel, and two alliances.
std::unique_ptr<MatchState> ended_round() {
    auto match = std::make_unique<MatchState>();
    TeamRegion& teams = match->data.teams;
    teams.team_count = 2;
    teams.teams[0].worm_count = 2;
    teams.teams[0].eliminated = 1;
    teams.teams[0].hud_figure = 75;
    WormRecord& worm = teams.teams[0].worms[1];
    worm.pending_damage = 1;
    worm.starting_health = 2;
    worm.health = -3;
    worm.damage_received = 4;
    worm.kills = 5;
    worm.damage_to_enemies = 6;
    worm.allies_killed = 7;
    worm.damage_to_allies = 8;
    worm.teleports = 9;
    worm.turn_seconds = 10;
    worm.alive_until_second = 11;
    worm.most_kills_in_a_turn = 12;
    worm.most_damage_in_a_turn = 13;
    worm.pickups_kind_1 = 14;
    worm.pickups_kind_4 = 15;
    worm.pickups_kind_2 = 16;
    worm.pickups_kind_5 = 17;
    worm.highest_flight = 18;
    worm.widest_flight = 19;
    worm.home_runs = 20;
    worm.turns_played = 21;
    worm.use_counts = {22, 23, 24, 25, 26};
    worm.shots_fired = 27;
    worm.shots_missed = 28;
    teams.teams[1].worm_count = 1;
    teams.teams[1].worms[0].health = 100;
    teams.teams[2].worm_count = 3;  // past the team count
    teams.alliance_group_count = 2;
    teams.inventories[0].counts[0] = 3;
    teams.inventories[1].counts[0] = 0x12345;
    teams.inventories[1].counts[70] = -1;
    teams.inventories[2].counts[0] = 9;  // past the group count
    StandingsList& alliances = match->transient.standings.alliances;
    alliances.count = 2;
    alliances.entries[0] = 1;
    match->transient.standings.teams[1].count = 1;
    match->transient.standings.teams[1].entries[0] = 2;
    match->data.frame.match_time_ms = 61000;
    match->data.frame.turn_time_ms = 4020;
    match->setup.snapshot_rule = 1;
    match->setup.snapshot_layout = 8;
    match->settings.participant_count = 3;
    return match;
}

}  // namespace

TEST_CASE("the results copy the teams' worms and the alliances' ammunition", "[round results]") {
    const auto match = ended_round();
    const RoundResults results = round_results(*match, EndState::ROUND_OVER);
    CHECK(results.end_state == EndState::ROUND_OVER);
    CHECK(results.match_time_ms == 61000);
    CHECK(results.turn_time_ms == 4020);
    CHECK(results.top_team == 2);
    CHECK(results.snapshot_rule == 1);
    CHECK(results.snapshot_layout == 8);
    CHECK(results.players == 3);
    REQUIRE(results.teams.size() == 2);
    CHECK(results.teams[0].eliminated == 1);
    CHECK(results.teams[0].panel_figure == 75);
    REQUIRE(results.teams[0].worms.size() == 2);
    CHECK(results.teams[0].worms[0] == WormResults{});
    CHECK(results.teams[0].worms[1] == WormResults{.pending_damage = 1,
                                                   .starting_health = 2,
                                                   .health = -3,
                                                   .damage_received = 4,
                                                   .kills = 5,
                                                   .damage_to_enemies = 6,
                                                   .allies_killed = 7,
                                                   .damage_to_allies = 8,
                                                   .teleports = 9,
                                                   .turn_seconds = 10,
                                                   .alive_until_second = 11,
                                                   .most_kills_in_a_turn = 12,
                                                   .most_damage_in_a_turn = 13,
                                                   .pickups_kind_1 = 14,
                                                   .pickups_kind_4 = 15,
                                                   .pickups_kind_2 = 16,
                                                   .pickups_kind_5 = 17,
                                                   .highest_flight = 18,
                                                   .widest_flight = 19,
                                                   .home_runs = 20,
                                                   .turns_played = 21,
                                                   .use_counts = {22, 23, 24, 25, 26},
                                                   .shots_fired = 27,
                                                   .shots_missed = 28});
    REQUIRE(results.teams[1].worms.size() == 1);
    CHECK(results.teams[1].worms[0].health == 100);
    REQUIRE(results.alliance_ammo.size() == 2);
    CHECK(results.alliance_ammo[0][0] == 3);
    // The low 16 bits of each count.
    CHECK(results.alliance_ammo[1][0] == 0x2345);
    CHECK(results.alliance_ammo[1][70] == -1);
}

TEST_CASE("the game state stands for the engine's end state 3", "[round results]") {
    const auto match = ended_round();
    match->data.random.game_state = GameState::OVER;
    CHECK(round_results(*match, EndState::ROUND_OVER).end_state == EndState::GAME_OVER);
    CHECK(round_results(*match, EndState::QUIT).end_state == EndState::QUIT);
    match->data.random.game_state = GameState::PLAYING;
    CHECK(round_results(*match, EndState::ROUND_OVER).end_state == EndState::ROUND_OVER);
}

TEST_CASE("an empty panel has no top team, and a negative count no lines", "[round results]") {
    const auto match = ended_round();
    match->transient.standings.alliances.count = 0;
    match->data.teams.team_count = 0xFFFFFFFF;
    match->data.teams.alliance_group_count = 0xFFFFFFFF;
    match->data.teams.teams[0].worm_count = -1;
    const RoundResults results = round_results(*match, EndState::ROUND_OVER);
    CHECK(results.top_team == 0);
    CHECK(results.teams.empty());
    CHECK(results.alliance_ammo.empty());
    match->data.teams.team_count = 1;
    CHECK(round_results(*match, EndState::ROUND_OVER).teams.at(0).worms.empty());
    // The top alliance's list may be empty too.
    match->transient.standings.alliances.count = 1;
    match->transient.standings.teams[1].count = 0;
    CHECK(round_results(*match, EndState::ROUND_OVER).top_team == 0);
}

TEST_CASE("the round's end query has the manager's announcement and whether the round is decided", "[round results]") {
    TestMatch match({1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    CHECK(round_end_query(match.state) == RoundEndQuery{});
    match.manager().turn.round_over = 1;
    CHECK(round_end_query(match.state) == RoundEndQuery{.seen_over = true, .decided = false, .sudden_death = false});
    // A game state set decides it.
    match.manager().turn.round_over = 0;
    match.state.data.random.game_state = static_cast<GameState>(2);  // any value but PLAYING
    CHECK(round_end_query(match.state) == RoundEndQuery{.seen_over = false, .decided = true, .sudden_death = false});
    match.state.data.random.game_state = GameState::PLAYING;
    match.manager().turn.sudden_death_turns = 2;
    CHECK(round_end_query(match.state) == RoundEndQuery{.seen_over = false, .decided = false, .sudden_death = true});
    match.manager().turn.sudden_death_turns = 0;
    match.manager().turn.sudden_death = 1;
    CHECK(round_end_query(match.state) == RoundEndQuery{.seen_over = false, .decided = false, .sudden_death = true});
}
