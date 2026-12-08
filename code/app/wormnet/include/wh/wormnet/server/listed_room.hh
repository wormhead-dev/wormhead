// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/wormnet/listed_game.hh>

#include <cstdint>
#include <string>
#include <vector>

namespace wh::wormnet {

// A WormNET room: one of the chat server's channels, and the games listed
// in it. Its texts are UTF-8.
struct ListedRoom {
    // As "#AnythingGoes".
    std::string name;
    std::string topic;
    // The players in the room, as the chat server counts them.
    std::int32_t players = 0;
    // Its games, the newest first.
    std::vector<ListedGame> games;
    // Whether its games were ever read: false while the server gave no page
    // of them.
    bool read = false;

    friend bool operator==(const ListedRoom&, const ListedRoom&) = default;
};

}  // namespace wh::wormnet
