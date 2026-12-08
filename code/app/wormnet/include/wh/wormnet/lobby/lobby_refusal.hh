// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/protocol/lobby/host.hh>

#include <string>

namespace wh::wormnet {

// A player a hosted lobby turned away as they joined: the nick their join
// named, in UTF-8 (none when it named none), the address they came from,
// and why.
struct LobbyRefusal {
    std::string nick;
    std::string address;
    protocol::lobby::Refusal refusal = protocol::lobby::Refusal::GAME_FULL;

    friend bool operator==(const LobbyRefusal&, const LobbyRefusal&) = default;
};

}  // namespace wh::wormnet
