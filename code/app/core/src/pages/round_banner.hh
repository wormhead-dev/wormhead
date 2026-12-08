// SPDX-License-Identifier: GPL-3.0-or-later
// How a match's pages show it between its rounds, online on the lobby and
// offline on Match setup: the title, the banner over the teams that says how
// the last round ended, and each team's wins as pips.
#pragma once

#include <match/rounds_played.hh>

#include <wh/rmlui/page_values.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The most wins a team's pips show, WA.exe's most in the scheme's picture:
// a scheme that asks for more shows the wins as words alone.
inline constexpr std::size_t PIP_SLOTS = 9;

// One of the match's teams between rounds: its name, its owner's nick,
// empty offline, its colour and its wins.
struct RoundTeam {
    std::string name;
    std::string owner;
    std::int32_t colour = 0;
    std::int32_t wins = 0;
};

// `parts` one after another, `last` before the last one and a comma before
// the others: with " and ", "Ewa", "Ewa and Ola", "Ewa, Ola and Zoe".
[[nodiscard]] std::string joined(std::span<const std::string> parts, std::string_view last);

// "no wins", "1 win", "2 wins".
[[nodiscard]] std::string wins_text(std::int32_t wins);

// The page's values between rounds: its `title`, "Round 2 over" or "Match
// over"; the result banner over the teams, its `banner_title` ("Red won
// round 1", "Round 2 was a draw", "Red won the match"), `banner_line`, the
// winner's teams and their owners, `banner_score` and `banner_score_note`
// on its right ("1 of 2", "wins to take the match"), none when no wins are
// needed, its swatch's `banner_colour`, the winner's colour class
// ("team-0"), none for a draw, and `banner_won`, whether a team won the
// round; and `match_note`, "Round 3 next" or "2 rounds played".
[[nodiscard]] rmlui::PageValues banner_values(const RoundsPlayed& rounds, std::span<const RoundTeam> teams);

// The teams' note between rounds: "First to 2 wins", or "One round".
[[nodiscard]] std::string wins_note(std::int32_t needed);

// A team's values between rounds: its `wins` ("no wins", "1 win"), `pips`,
// whether its pips show, each pip's `pip_0` to `pip_8`, "won", "left" or
// none past the wins needed, and whether it is the round's `winner`. None
// of them show without rounds or a team.
[[nodiscard]] rmlui::PageFields team_wins(const RoundsPlayed* rounds, const RoundTeam* team);

}  // namespace wh::app
