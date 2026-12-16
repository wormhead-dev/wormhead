// SPDX-License-Identifier: GPL-3.0-or-later
// wh::app::HostingOptions -- where the games the player hosts open, as the
// run names it (AppOptions::hosting).
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/name_lookup.hh>
#include <wh/protocol/wormnat/control.hh>
#include <wh/protocol/wormnet/http.hh>

#include <cstdint>
#include <optional>
#include <string>

namespace wh::app {

// Where the games the player hosts open, which the run names: WormNET's
// server that lists them, the WormNAT2 proxy their players come through,
// this machine's own addresses, where a game on the local network answers
// the lists' queries and where it is announced, and where players connect.
// Left as they are, nobody is reached: a game hosted on WormNET fails for
// want of its proxy or of an address, and one on the local network answers
// on this machine alone, on a port the system picks.
struct HostingOptions {
    std::string server;
    std::uint16_t server_port = protocol::wormnet::http::DEFAULT_PORT;
    std::string proxy;
    std::uint16_t proxy_port = protocol::wormnat::CONTROL_PORT;
    // This machine's addresses, looked up once as the app starts, as WA.exe
    // looks them up: a game hosted directly is listed at the one it picks
    // (protocol::wormnet::hosting_address). With none picked, or the lookup
    // not done as the game opens, its connection to WormNET gives the
    // address. A machine that moves to another network keeps the address
    // it had, as in WA.exe.
    std::optional<network::NameLookup> own_addresses;
    network::Endpoint local_answer_at{.address = network::LOOPBACK};
    std::optional<network::Endpoint> local_announce_at;
    network::Endpoint game_at{.address = network::LOOPBACK};
    // The host's two-letter ISO 3166-1 country code for WormNET's flag and
    // country fields (as "PL"); empty when none is known.
    std::string country{};
};

}  // namespace wh::app
