// SPDX-License-Identifier: GPL-3.0-or-later
// A match's totals added up over its rounds, and the statistics its teams
// add to their saved teams once it is over.
#include <wh/assets/game_files/team.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/team_choice.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

using wh::assets::TeamStatistic;
using wh::game::MatchTotals;
using wh::game::TeamTotals;
using wh::sim::setup::MatchRequest;
using wh::sim::setup::TeamChoice;

namespace {

constexpr std::int8_t HUMAN = 0;
constexpr std::int8_t COMPUTER = -20;
constexpr std::int8_t OTHER_MACHINE = 3;
// A name's letter as a team record holds it.
constexpr auto TO_BYTE = [](char letter) { return static_cast<std::uint8_t>(letter); };

std::vector<std::uint8_t> name_bytes(std::string_view name) {
    std::vector<std::uint8_t> bytes;
    std::ranges::transform(name, std::back_inserter(bytes), TO_BYTE);
    return bytes;
}

// A match team named `name`, of `player`, from the store's place `store`,
// with `wins`.
TeamChoice match_team(std::string_view name, std::int8_t player, std::int8_t store, std::uint8_t wins) {
    TeamChoice team;
    team.name = name_bytes(name);
    team.player = player;
    team.store_index = store;
    team.wins = wins;
    return team;
}

// A worm's line of a round's results with `kills` and `allies_killed`.
wh::sim::WormResults worm(std::uint32_t kills, std::uint32_t allies_killed) {
    wh::sim::WormResults line;
    line.kills = kills;
    line.allies_killed = allies_killed;
    return line;
}

// A round of `request`'s match whose teams, named `names` in the round's
// order, have the worms `worms`.
wh::game::PlayedRound round(const MatchRequest& request, const std::vector<std::string_view>& names,
                            const std::vector<std::vector<wh::sim::WormResults>>& worms) {
    wh::game::PlayedRound played;
    played.counted = request;
    for (std::size_t team = 0; team < names.size(); ++team) {
        auto& name = played.launched.settings.roster.at(team).name;
        std::ranges::transform(names[team].substr(0, name.size() - 1), name.begin(), TO_BYTE);
        played.results.teams.push_back({.worms = worms[team], .eliminated = 0, .panel_figure = 0});
    }

    return played;
}

std::uint32_t figure(const wh::assets::Team& team, TeamStatistic statistic) {
    return team.statistic(statistic).multiplayer;
}

}  // namespace

TEST_CASE("a match's totals add up each round's worms in the row of the match team of their team's name",
          "[match-statistics]") {
    MatchRequest request;
    request.teams.at(0) = match_team("1-UP", HUMAN, 0, 0);
    request.teams.at(2) = match_team("2-UP", HUMAN, 1, 0);

    // The round's teams in an order of their own.
    MatchTotals totals;
    totals.add_round(round(request, {"2-UP", "1-UP"}, {{worm(1, 0), worm(2, 1)}, {worm(0, 1)}}));
    CHECK(totals.team(0) == TeamTotals{.kills = 0, .allies_killed = 1});
    CHECK(totals.team(1) == TeamTotals{});
    CHECK(totals.team(2) == TeamTotals{.kills = 3, .allies_killed = 1});

    // A later round adds to them; a team no match team names adds nothing.
    totals.add_round(round(request, {"1-UP", "Nobody"}, {{worm(4, 0)}, {worm(5, 5)}}));
    CHECK(totals.team(0) == TeamTotals{.kills = 4, .allies_killed = 1});
    CHECK(totals.team(2) == TeamTotals{.kills = 3, .allies_killed = 1});
}

TEST_CASE("a match team's name is its first 16 bytes, and the first team of a name takes its rounds",
          "[match-statistics]") {
    MatchRequest request;
    // The roster keeps a name's first 16 bytes.
    request.teams.at(1) = match_team("Sixteen letters!+", HUMAN, 0, 0);
    request.teams.at(3) = match_team("Twins", HUMAN, 1, 0);
    request.teams.at(4) = match_team("Twins", HUMAN, 2, 0);
    // Two names that differ in their 16th byte only are two teams.
    request.teams.at(0) = match_team("Fifteen letters1", HUMAN, 3, 0);
    request.teams.at(2) = match_team("Fifteen letters2", HUMAN, 4, 0);

    MatchTotals totals;
    totals.add_round(round(request, {"Sixteen letters!", "Twins", "Twins", "Fifteen letters2", "Fifteen letters1"},
                           {{worm(1, 0)}, {worm(2, 0)}, {worm(3, 0)}, {worm(4, 0)}, {worm(6, 0)}}));
    CHECK(totals.team(1).kills == 1);
    CHECK(totals.team(3).kills == 5);
    CHECK(totals.team(4).kills == 0);
    CHECK(totals.team(0).kills == 6);
    CHECK(totals.team(2).kills == 4);
}

TEST_CASE("a match over adds a game won or lost, the kills and the allies killed to this machine's saved teams",
          "[match-statistics]") {
    constexpr std::int8_t WINS_NEEDED = 2;
    std::array<wh::assets::Team, 4> store{};
    store[1].statistics.at(std::to_underlying(TeamStatistic::GAMES_WON)) = {.multiplayer = 7, .deathmatch = 9};

    MatchRequest request;
    request.local_slot = 1;
    request.teams.at(0) = match_team("Winner", 1, 1, WINS_NEEDED);
    request.teams.at(1) = match_team("Loser", 1, 2, 1);
    request.teams.at(2) = match_team("Computer", COMPUTER, 3, 0);
    // Another machine's teams, and a team not from the store, count nothing.
    request.teams.at(3) = match_team("Guest", OTHER_MACHINE, 0, 0);
    request.teams.at(4) = match_team("Unsaved", 1, -1, 0);
    MatchTotals totals;
    totals.add_round(round(request, {"Winner", "Loser", "Guest"}, {{worm(3, 1)}, {worm(2, 0)}, {worm(9, 9)}}));

    wh::game::count_match_statistics(store, request, WINS_NEEDED, totals);
    const wh::assets::Team& winner = store[1];
    CHECK(winner.statistic(TeamStatistic::GAMES_WON) == wh::assets::TeamStat{.multiplayer = 8, .deathmatch = 9});
    CHECK(figure(winner, TeamStatistic::GAMES_LOST) == 0);
    CHECK(figure(winner, TeamStatistic::KILLS) == 3);
    CHECK(figure(winner, TeamStatistic::KILLED) == 1);
    CHECK(figure(store[2], TeamStatistic::GAMES_WON) == 0);
    CHECK(figure(store[2], TeamStatistic::GAMES_LOST) == 1);
    CHECK(figure(store[2], TeamStatistic::KILLS) == 2);
    CHECK(figure(store[3], TeamStatistic::GAMES_LOST) == 1);
    CHECK(store[0] == wh::assets::Team());
    // Nothing adds to the games drawn.
    CHECK(std::ranges::all_of(store, [](const wh::assets::Team& team) {
        return team.statistic(TeamStatistic::GAMES_DRAWN) == wh::assets::TeamStat{};
    }));
}

TEST_CASE("a match's wins are compared as signed bytes, none needed is a win for all, and the figures wrap",
          "[match-statistics]") {
    constexpr std::uint8_t MOST_WINS = 200;
    constexpr std::uint32_t NEARLY_WRAPPED = 0xFFFFFFFFU;
    std::array<wh::assets::Team, 2> store{};
    store[0].statistics.at(std::to_underlying(TeamStatistic::KILLS)).multiplayer = NEARLY_WRAPPED;

    MatchRequest request;
    request.teams.at(0) = match_team("1-UP", HUMAN, 0, 0);
    // 200 is -56 as a signed byte: fewer than one win.
    request.teams.at(1) = match_team("2-UP", HUMAN, 1, MOST_WINS);
    MatchTotals totals;
    totals.add_round(round(request, {"1-UP"}, {{worm(2, 0)}}));

    wh::game::count_match_statistics(store, request, 0, totals);
    CHECK(figure(store[0], TeamStatistic::GAMES_WON) == 1);
    CHECK(figure(store[0], TeamStatistic::KILLS) == 1);
    CHECK(figure(store[1], TeamStatistic::GAMES_LOST) == 1);

    // A store place past the store's teams counts nothing.
    request.teams.at(0) = match_team("1-UP", HUMAN, 2, 0);
    wh::game::count_match_statistics(store, request, 1, totals);
    CHECK(figure(store[0], TeamStatistic::GAMES_LOST) == 0);
    CHECK(figure(store[1], TeamStatistic::GAMES_LOST) == 2);
}
