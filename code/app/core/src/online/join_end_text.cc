// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/join_end_text.hh>

namespace wh::app {

std::string join_end_text(protocol::lobby::End end) {
    using protocol::lobby::End;
    switch (end) {
    case End::NONE:
    case End::LEFT:
        break;
    case End::TIMED_OUT:
        return "The game didn't answer.";
    case End::CONNECTION_LOST:
        return "The game closed, or the connection to it broke.";
    case End::PASSWORD_TIMED_OUT:
        return "No password was given in time.";
    case End::WRONG_PASSWORD:
        return "The password was wrong.";
    case End::NICK_REFUSED:
        return "A player there has your name, or the game doesn't take it.";
    case End::GAME_FULL:
        return "The game is full.";
    case End::WRONG_GAME_ID:
        return "It takes its players from WormNET's list only.";
    case End::WRONG_PROTOCOL:
        return "The game runs a version this one can't join.";
    case End::UNSUPPORTED_HOST:
        return "Its host is an old build this one can't join.";
    case End::INVALID_DATA:
        return "It sent something this one couldn't read.";
    case End::GAME_CLOSED:
        // The host closed the game, or sent the player away: WA.exe's
        // player is told the same for both.
        return "The host removed you from the game.";
    case End::START_REFUSED:
        return "It started with something this one couldn't take.";
    case End::STARTED:
        // The round plays: the lobby shows this only until the match does.
        return "The game started.";
    case End::ROUND_UNFINISHED:
    case End::QUIT_TAKEN:
        return "The match ended.";
    case End::UNPLAYABLE_RULES:
        return "The game's WORMHEAD rules are ones this version can't play.";
    }

    return {};
}

}  // namespace wh::app
