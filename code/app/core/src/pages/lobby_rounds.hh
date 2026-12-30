// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pages/lobby_page.hh>
#include <pages/round_banner.hh>

#include <wh/rmlui/page_values.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// The rounds a team must win to take the match, the scheme's; none (0) when
// the match is a single round, or no scheme shows.
[[nodiscard]] std::int32_t wins_needed(const LobbyShown& shown);

// The lobby page's values between the rounds of a match: `between`; the
// page's `title`, "Lobby", "Round 2 over" or "Match over"; the result
// banner over the teams, its `banner_title` ("Red won round 1", "Round 2 was
// a draw", "Red won the match"), `banner_line`, the winner's teams and their
// owners, `banner_score` and `banner_score_note` on its right ("1 of 2",
// "wins to take the match"), none when no wins are needed, its swatch's
// `banner_colour`, the winner's colour class ("team-0"), none for a draw, and
// `banner_won`, whether a team won the round; the Match panel's
// `match_note`, "Round 3 next" or "2 rounds played", and its `lock_line`;
// and the window that asks before leaving, its `leave_title`, `leave_line`
// and its button's `leave_text`. In the lobby, `between` is false and the
// words are empty, but the title.
[[nodiscard]] rmlui::PageValues rounds_values(const LobbyShown& shown);

// The Teams panel's note between rounds: "First to 2 wins", or "One round".
[[nodiscard]] std::string wins_note(const LobbyShown& shown);

// A team's place's values between rounds: its `wins` ("no wins", "1 win"),
// `pips`, whether its pips show, each pip's `pip_0` to `pip_8`, "won",
// "left" or none past the wins needed, and whether it is the round's
// `winner`. None of them show for a free place and in the lobby.
[[nodiscard]] rmlui::PageFields place_wins(const LobbyShown& shown, const wormnet::LobbyTeamRow* team);

// The chip on a player's row: in the lobby whether the player is ready;
// between rounds whether it is back from the round, or on the host's side
// that it left the game or its connection is gone, and on the end screen
// once everyone is back, whether a joined player is ready. Its words, and
// its class: "ready", "back", "coming", "left", "lost" or none.
struct PlayerChip {
    std::string state;
    std::string_view chip;
};

[[nodiscard]] PlayerChip player_chip(const wormnet::LobbyPlayer& player, const LobbyShown& shown, bool everyone_back);

// Whether every player is back from the round.
[[nodiscard]] bool everyone_back(std::span<const wormnet::LobbyPlayer> players);

// Whom a line waits for, `you` among them or not: up to three by name, "you,
// Ewa and Zoe", and more by how many they are, "you and 4 others" or "5
// players", so the line leaves the list its room in the narrowest window.
[[nodiscard]] std::string waited_for(std::vector<std::string> nicks, bool you = false);

// The line under the players between rounds, which names whom it waits for,
// and on the host's end screen also whose game is too old to go back to the
// lobby, or that too few sides are left for the next round: the host's, and
// the one of a game joined.
[[nodiscard]] std::string host_rounds_line(const LobbyRounds& rounds, std::span<const wormnet::LobbyPlayer> players);
[[nodiscard]] std::string joined_rounds_line(const LobbyShown& shown, const LobbyRounds& rounds, const LobbyJoin& join,
                                             std::span<const wormnet::LobbyPlayer> players);

// The footer's line between rounds while no row is lit, which says what the
// main action does, or on the host's end screen why there is none: the
// host's and a joined player's.
[[nodiscard]] std::string host_rounds_help(const LobbyRounds& rounds);
[[nodiscard]] std::string joined_rounds_help(const LobbyRounds& rounds, std::span<const wormnet::LobbyPlayer> players);

// The host's START between rounds, its words on the button and on its key's
// hint, and what the footer tells of it as it is lit: "START ROUND 3",
// "Start round 3", and "BACK TO THE LOBBY", "Back to the lobby" once the
// match is over.
struct RoundsStart {
    std::string text;
    std::string hint;
    std::string help;
};

[[nodiscard]] RoundsStart rounds_start(const LobbyRounds& rounds);

// What the footer tells of the end screen's Back to the lobby as it is lit,
// which says why it can't go back: whose game is too old, or that someone
// isn't back yet.
[[nodiscard]] std::string back_to_lobby_help(const LobbyRounds& rounds);

}  // namespace wh::app
