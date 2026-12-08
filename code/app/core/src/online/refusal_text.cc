// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/refusal_text.hh>

namespace wh::app {

std::string refusal_text(const wormnet::LobbyRefusal& refused, std::string_view host_nick, bool in_room) {
    switch (refused.refusal) {
    case protocol::lobby::Refusal::GAME_FULL:
        return "The game is full.";
    case protocol::lobby::Refusal::WRONG_GAME_ID:
        return in_room ? "It didn't come from WormNET's list, where a game in a room takes its players from."
                       : "It asked for another game than this one.";
    case protocol::lobby::Refusal::NICK_NOT_VALID:
        return "Its name is empty, or has a letter the game doesn't take.";
    case protocol::lobby::Refusal::NICK_TAKEN:
        return refused.nick == host_nick ? "It has the same name as you." : "Another player in the game has that name.";
    case protocol::lobby::Refusal::PLAYER_NOT_VALID:
        return "It sent a player the game doesn't take.";
    case protocol::lobby::Refusal::WRONG_PASSWORD:
        return "It gave the wrong password.";
    case protocol::lobby::Refusal::TOO_OLD:
        return "Its Worms Armageddon is too old to join.";
    }

    return {};
}

}  // namespace wh::app
