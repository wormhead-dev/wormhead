// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <array>
#include <cstddef>
#include <deque>
#include <span>
#include <string_view>
#include <vector>

namespace wh::wormnet {

// What a lobby's screen shows of its rows, its teams and its chat lines, the
// host's and a player's alike, in UTF-8.

// The host's rows whose connection is gone between rounds: with no word
// from the player, and after the player said it leaves the game.
struct GoneRows {
    std::span<const std::size_t> lost;
    std::span<const std::size_t> left;
};

// The players the rows hold, from the host's row down; `between_rounds`,
// whether each is back from the round, which the row's flag says only then,
// and whether its row is one of the `gone` ones.
[[nodiscard]] std::vector<LobbyPlayer> lobby_players(
    const std::array<protocol::lobby::PlayerRow, protocol::lobby::PLAYER_ROWS>& rows, bool between_rounds,
    const GoneRows& gone = {});

// The teams, in the lobby's order, each named with its owner's nick.
[[nodiscard]] std::vector<LobbyTeamRow> lobby_teams(
    std::span<const protocol::lobby::LobbyTeam> teams,
    const std::array<protocol::lobby::PlayerRow, protocol::lobby::PLAYER_ROWS>& rows);

// The chat lines, the oldest first, as the player whose nick is `own`, in
// the wire's code page, sees them: a private line from `own` is one it sent.
[[nodiscard]] std::vector<LobbyChatLine> lobby_chat(const std::deque<protocol::lobby::ChatLine>& lines,
                                                    std::string_view own);

}  // namespace wh::wormnet
