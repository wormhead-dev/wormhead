// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// What the pages call the local network, where they name a room.
inline constexpr std::string_view LOCAL_NETWORK_NAME = "Local network";

// Where the player hosts a game, as a head of the WormNET page offers it:
// in a WormNET room, or on the local network.
struct HostPlace {
    // The room, as "#AnythingGoes"; none on the local network.
    std::optional<std::string> room;

    friend bool operator==(const HostPlace&, const HostPlace&) = default;
};

}  // namespace wh::app
