// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>

namespace wh::wormnet {

// A game to join. Its texts are UTF-8.
struct ListedGame {
    std::string name;
    // The host's nick.
    std::string host;
    // The WormNET channel that lists it, as "#AnythingGoes", and the
    // channel's topic. Both empty for a game found on the local network.
    std::string channel;
    std::string topic;
    // The host's country in two letters; empty when the game names none.
    std::string country;
    bool password = false;
    bool local_network = false;
    // Where the host takes players, and the id a join names on WormNET (0 on
    // the local network).
    std::string address;
    std::uint16_t port = 0;
    std::int32_t id = 0;

    friend bool operator==(const ListedGame&, const ListedGame&) = default;
};

}  // namespace wh::wormnet
