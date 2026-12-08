// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_statistics.hh>

#include <wh/assets/game_files/team.hh>

#include <cstdint>

namespace wh::game {

namespace {

// The weights of WA.exe's points.
constexpr std::uint32_t WIN_WEIGHT = 3;
constexpr std::uint32_t MARGIN_WEIGHT = 2;
constexpr std::uint32_t POINTS_SCALE = 2;

// The bit of the sum the team's info tests before it shows the points: bit 30,
// not the sign.
constexpr std::uint32_t TEAM_INFO_GUARD = 0x40000000U;

std::uint32_t multiplayer(const assets::Team& team, assets::TeamStatistic statistic) {
    return team.statistic(statistic).multiplayer;
}

// 3 × games won + 2 × (kills − games lost) − allies killed. Unsigned, so
// the sums wrap as WA.exe's integers do; the bits are the same as its
// signed result's.
std::uint32_t points_sum(const assets::Team& team) {
    using assets::TeamStatistic;
    const std::uint32_t margin = multiplayer(team, TeamStatistic::KILLS) - multiplayer(team, TeamStatistic::GAMES_LOST);
    return (WIN_WEIGHT * multiplayer(team, TeamStatistic::GAMES_WON)) + (MARGIN_WEIGHT * margin) -
           multiplayer(team, TeamStatistic::KILLED);
}

}  // namespace

std::int32_t team_points(const assets::Team& team) {
    return static_cast<std::int32_t>(POINTS_SCALE * points_sum(team));
}

std::int32_t team_info_points(const assets::Team& team) {
    const std::uint32_t sum = points_sum(team);
    if ((sum & TEAM_INFO_GUARD) != 0U) {
        return 0;
    }

    return static_cast<std::int32_t>(POINTS_SCALE * sum);
}

std::int32_t shown_statistic(const assets::Team& team, assets::TeamStatistic statistic) {
    const assets::TeamStat stat = team.statistic(statistic);
    return static_cast<std::int32_t>(stat.multiplayer + stat.deathmatch);
}

}  // namespace wh::game
