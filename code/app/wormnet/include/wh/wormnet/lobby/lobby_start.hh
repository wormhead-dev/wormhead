// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

namespace wh::wormnet {

// A player of a hosted lobby whose game can't play what the host chose: the
// map, the scheme, or both.
struct UnplayablePlayer {
    // In UTF-8.
    std::string nick;
    bool map = false;
    bool scheme = false;

    friend bool operator==(const UnplayablePlayer&, const UnplayablePlayer&) = default;
};

// The host's START as a hosted lobby stands, as WA.exe's start button
// decides it, and WORMHEAD's own rule for simultaneous turns.
struct LobbyStart {
    // A team is in the game.
    bool teams = false;
    // A team is in, and every player is ready, or the host is in alone.
    bool ready = false;
    // The players whose game can't play the map or the scheme, in the
    // lobby's order.
    std::vector<UnplayablePlayer> unplayable;
    // A player of version 3.6.28 is in with one of an older version, and
    // the two can't play together.
    bool version_conflict = false;
    // WORMHEAD's own: the players who bring more than one team to
    // simultaneous turns, in the lobby's order, in UTF-8. A round there plays
    // one team of each player, so the others would never move.
    std::vector<std::string> several_teams;

    // START starts the game: the lobby's own rule, as it takes the start, and
    // no player with several teams where each plays one.
    bool startable = false;

    friend bool operator==(const LobbyStart&, const LobbyStart&) = default;
};

}  // namespace wh::wormnet
