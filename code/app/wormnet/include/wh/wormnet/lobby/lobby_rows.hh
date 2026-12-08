// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/protocol/lobby/round_over.hh>

#include <cstddef>
#include <cstdint>
#include <string>

namespace wh::wormnet {

// A player in a lobby, as its row shows the player.
struct LobbyPlayer {
    // In UTF-8.
    std::string nick;
    bool host = false;
    bool ready = false;
    // Between rounds, the player is back from the round. Never in the lobby.
    bool back = false;
    // Between rounds, on the host's side: the player's connection is gone,
    // with no word that it leaves (`lost`), or after the player said it
    // leaves the game (`left`). It counts as back, and its row goes once
    // everyone else is.
    bool lost = false;
    bool left = false;

    friend bool operator==(const LobbyPlayer&, const LobbyPlayer&) = default;
};

// A team in a lobby, as its row shows the team.
struct LobbyTeamRow {
    // The team's name and its owner's nick, in UTF-8.
    std::string name;
    std::string owner;
    // 0 to 5, red to cyan: teams of one colour play as allies.
    std::uint8_t colour = 0;
    std::uint8_t worms = 0;
    // -1 for a quarter less energy, 1 for a quarter more.
    std::int8_t handicap = 0;
    // The rounds of the match it won.
    std::uint8_t wins = 0;
    // Its slot in the lobby, 0 to 5, which the host's changes to it name.
    std::size_t slot = 0;

    friend bool operator==(const LobbyTeamRow&, const LobbyTeamRow&) = default;
};

// The rounds of the match played so far, as a lobby's screens between
// rounds show them: how many, and how the last one ended. None in the lobby.
struct PlayedRounds {
    std::int32_t count = 0;
    protocol::lobby::RoundOver last;

    friend bool operator==(const PlayedRounds&, const PlayedRounds&) = default;
};

// What a chat line of a lobby is, to the player whose screen shows it.
enum class ChatKind : std::uint8_t {
    // Said to everyone.
    EVERYONE,
    // What its sender does: its text starts with the sender's nick.
    ACTION,
    // Said to this player alone: on the host's screen, to the host.
    PRIVATE,
    // Said by this player to one other, the line's `to`.
    SENT_PRIVATE,
};

// A chat line of a lobby, as a player's screen shows it.
struct LobbyChatLine {
    ChatKind kind = ChatKind::EVERYONE;
    // Its sender's nick, in UTF-8. A line WA.exe can't split into its parts
    // has no sender, and its whole self as its text.
    std::string from;
    // Whom this player said a private line to, in UTF-8, as it was typed,
    // so none when it named none; none for every other line.
    std::string to;
    std::string text;

    friend bool operator==(const LobbyChatLine&, const LobbyChatLine&) = default;
};

}  // namespace wh::wormnet
