// SPDX-License-Identifier: GPL-3.0-or-later
// A saved team's statistics as WA.exe shows them: its points in the team
// lists and its figures and points on the team info page.
#pragma once

#include <wh/assets/game_files/team.hh>

#include <cstdint>

namespace wh::game {

// A saved team's points, as WA.exe's team lists show them: 2 × (3 × games won +
// 2 × (kills − games lost) − allies killed), on the multiplayer column, in
// WA.exe's 32-bit integers, which wrap.
[[nodiscard]] std::int32_t team_points(const assets::Team& team);

// A saved team's points, as WA.exe's team info shows them: team_points, but 0
// where the sum inside the brackets has bit 30 set, as every sum from -2^30 to
// -1 has.
[[nodiscard]] std::int32_t team_info_points(const assets::Team& team);

// A saved team's statistic as WA.exe's team info shows it: its columns added up
// in 32 bits that wrap, read as signed. WA.exe adds a third column the file
// doesn't hold, which nothing in WA.exe writes.
[[nodiscard]] std::int32_t shown_statistic(const assets::Team& team, assets::TeamStatistic statistic);

}  // namespace wh::game
