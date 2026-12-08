// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/udp_socket.hh>
#include <wh/protocol/lan/discovery.hh>

#include <memory>
#include <optional>
#include <utility>

namespace wh::wormnet {

// A hosted game on the local network, as a WA host is there: the lists'
// queries are answered with the game's record while players can join, and
// the record is sent to everyone when the host says so.
class LanRecord {
public:
    LanRecord(network::UdpSocket&& socket, std::optional<network::Endpoint> announce_at)
        : socket_(std::move(socket))
        , announce_at_(announce_at) {}

    // A record whose queries come to `answer_at`, and which is announced at
    // `announce_at` when there is one. None when the port did not open.
    [[nodiscard]] static std::unique_ptr<LanRecord> open(network::Endpoint answer_at,
                                                         std::optional<network::Endpoint> announce_at);

    // Reads the queries that came, and answers them with `game` while it is
    // joinable.
    void update(const protocol::lan::Game& game);

    // Sends `game` to where the game is announced.
    void announce(const protocol::lan::Game& game);

private:
    network::UdpSocket socket_;
    std::optional<network::Endpoint> announce_at_;
    protocol::lan::HostDiscovery queries_;
};

}  // namespace wh::wormnet
