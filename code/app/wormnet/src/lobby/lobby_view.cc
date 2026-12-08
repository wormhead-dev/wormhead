// SPDX-License-Identifier: GPL-3.0-or-later
#include <lobby/lobby_view.hh>

#include <wire_text.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace wh::wormnet {

namespace {

namespace lobby = protocol::lobby;

ChatKind chat_kind(std::string_view type) {
    if (type == "SYS") {
        return ChatKind::ACTION;
    }

    return type == "PRV" ? ChatKind::PRIVATE : ChatKind::EVERYONE;
}

}  // namespace

std::vector<LobbyPlayer> lobby_players(const std::array<lobby::PlayerRow, lobby::PLAYER_ROWS>& rows,
                                       bool between_rounds, const GoneRows& gone) {
    std::vector<LobbyPlayer> players;
    for (std::size_t at = 0; at < rows.size(); ++at) {
        const lobby::PlayerRow& row = rows[at];
        if (row[lobby::row::PRESENT] != 0) {
            players.push_back({.nick = utf8_from_wire(lobby::row_text(row, lobby::row::NICK)),
                               .host = at == 0,
                               .ready = row[lobby::row::READY] != 0,
                               .back = between_rounds && row[lobby::row::LOADED] != 0,
                               .lost = between_rounds && std::ranges::contains(gone.lost, at),
                               .left = between_rounds && std::ranges::contains(gone.left, at)});
        }
    }

    return players;
}

std::vector<LobbyTeamRow> lobby_teams(std::span<const lobby::LobbyTeam> teams,
                                      const std::array<lobby::PlayerRow, lobby::PLAYER_ROWS>& rows) {
    std::vector<LobbyTeamRow> shown;
    for (const lobby::LobbyTeam& team : teams) {
        // A row of the table, as the lobby takes a team only from a row that
        // is in: past it, the team would have no owner to name.
        const std::size_t owner = team.data[lobby::team::OWNER];
        shown.push_back(
            {.name = utf8_from_wire(lobby::team_text(team.data, lobby::team::NAME)),
             .owner = owner < rows.size() ? utf8_from_wire(lobby::row_text(rows[owner], lobby::row::NICK)) : "",
             .colour = team.data[lobby::team::COLOUR],
             .worms = team.data[lobby::team::WORMS],
             .handicap = static_cast<std::int8_t>(team.data[lobby::team::HANDICAP]),
             .wins = team.data[lobby::team::WINS],
             .slot = team.slot});
    }

    return shown;
}

std::vector<LobbyChatLine> lobby_chat(const std::deque<lobby::ChatLine>& lines, std::string_view own) {
    std::vector<LobbyChatLine> shown;
    for (const lobby::ChatLine& line : lines) {
        const ChatKind kind = chat_kind(line.type);
        const bool sent = kind == ChatKind::PRIVATE && line.from == own;
        shown.push_back({.kind = sent ? ChatKind::SENT_PRIVATE : kind,
                         .from = utf8_from_wire(line.from),
                         .to = sent ? utf8_from_wire(line.to) : std::string(),
                         .text = utf8_from_wire(line.text)});
    }

    return shown;
}

}  // namespace wh::wormnet
