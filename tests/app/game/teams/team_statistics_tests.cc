// SPDX-License-Identifier: GPL-3.0-or-later
// A saved team's points and figures, as WA.exe's team lists and team info
// show them.
#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/team_statistics.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <utility>

using wh::assets::Team;
using wh::assets::TeamStat;
using wh::assets::TeamStatistic;
using wh::game::shown_statistic;
using wh::game::team_info_points;
using wh::game::team_points;

namespace {

void set(Team& team, TeamStatistic statistic, TeamStat stat) {
    team.statistics.at(std::to_underlying(statistic)) = stat;
}

// A team whose multiplayer column holds `won`, `lost`, `kills` and
// `killed`.
Team team_with(std::uint32_t won, std::uint32_t lost, std::uint32_t kills, std::uint32_t killed) {
    Team team;
    set(team, TeamStatistic::GAMES_WON, {.multiplayer = won, .deathmatch = 0});
    set(team, TeamStatistic::GAMES_LOST, {.multiplayer = lost, .deathmatch = 0});
    set(team, TeamStatistic::KILLS, {.multiplayer = kills, .deathmatch = 0});
    set(team, TeamStatistic::KILLED, {.multiplayer = killed, .deathmatch = 0});
    return team;
}

}  // namespace

TEST_CASE("a team's points are WA's: twice three per win, two per kill over a loss, less a team kill",
          "[team-statistics]") {
    CHECK(team_points(Team()) == 0);
    // 2 × (3 × 12 + 2 × (58 − 7) − 3)
    CHECK(team_points(team_with(12, 7, 58, 3)) == 270);
    // Fewer kills than games lost gives fewer points, below zero too.
    CHECK(team_points(team_with(0, 5, 1, 2)) == -20);

    // The deathmatch column and the games drawn count for nothing.
    Team team = team_with(1, 0, 0, 0);
    set(team, TeamStatistic::GAMES_WON, {.multiplayer = 1, .deathmatch = 9});
    set(team, TeamStatistic::GAMES_DRAWN, {.multiplayer = 4, .deathmatch = 4});
    CHECK(team_points(team) == 6);
}

TEST_CASE("a team's points wrap as WA's 32-bit integers do", "[team-statistics]") {
    constexpr std::uint32_t HALF_WAY = 0x40000000U;
    // 2 × 2 × 2^30 is 2^32, which wraps to 0.
    CHECK(team_points(team_with(0, 0, HALF_WAY, 0)) == 0);
    // 2 × 3 × 2^30 is 6 × 2^30, which wraps to 2^31: the lowest int.
    CHECK(team_points(team_with(HALF_WAY, 0, 0, 0)) == std::numeric_limits<std::int32_t>::min());
}

TEST_CASE("a team's points on its team info are 0 where WA's sum has bit 30 set", "[team-statistics]") {
    CHECK(team_info_points(Team()) == 0);
    CHECK(team_info_points(team_with(12, 7, 58, 3)) == 270);
    // A sum just below zero has bit 30 set, so it shows 0 where the lists
    // show -20.
    CHECK(team_info_points(team_with(0, 5, 1, 2)) == 0);

    // 2^30 - 1 is the highest sum shown; 2^30 has the bit and shows 0.
    constexpr std::uint32_t HIGHEST = 0x3FFFFFFFU;
    CHECK(team_info_points(team_with(0, 0, 0, 0U - HIGHEST)) == 2 * static_cast<std::int32_t>(HIGHEST));
    CHECK(team_info_points(team_with(0, 0, 0, 0U - (HIGHEST + 1U))) == 0);
    // Bit 31 set without bit 30 is shown: 0 - 0x7FFFFFFB is 0x80000005,
    // and twice it wraps to 10.
    CHECK(team_info_points(team_with(0, 0, 0, 0x7FFFFFFBU)) == 10);
}

TEST_CASE("a team's figure adds up its columns as WA's team info shows it, signed", "[team-statistics]") {
    Team team;
    set(team, TeamStatistic::KILLS, {.multiplayer = 5, .deathmatch = 3});
    set(team, TeamStatistic::GAMES_LOST, {.multiplayer = 0xFFFFFFFFU, .deathmatch = 2});
    set(team, TeamStatistic::GAMES_DRAWN, {.multiplayer = 0x7FFFFFFFU, .deathmatch = 1});
    CHECK(shown_statistic(team, TeamStatistic::KILLS) == 8);
    CHECK(shown_statistic(team, TeamStatistic::GAMES_LOST) == 1);
    CHECK(shown_statistic(team, TeamStatistic::GAMES_WON) == 0);
    // 2^31 and over shows below zero.
    CHECK(shown_statistic(team, TeamStatistic::GAMES_DRAWN) == std::numeric_limits<std::int32_t>::min());
}
