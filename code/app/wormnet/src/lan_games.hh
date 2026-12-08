// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/udp_socket.hh>
#include <wh/protocol/lan/discovery.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::wormnet {

// How long a game stays listed after its host's last answer: three queries.
inline constexpr std::int64_t LAN_GAME_KEPT = 3 * protocol::lan::QUERY_INTERVAL_MS;

// The games hosted on the local network: WA's query sent every two seconds,
// and the hosts' answers kept for as long as they keep coming.
class LanGames {
public:
    struct Found {
        // The answer's sender, with the port the game takes players on. A
        // host that answers from two of its addresses is listed at each.
        network::Endpoint host;
        protocol::lan::Game game;
        std::int64_t seen = 0;
    };

    // `ask_at` is where the query goes.
    explicit LanGames(network::Endpoint ask_at) : ask_at_(ask_at) {}

    // Whether the games changed.
    bool update(std::int64_t now);

    // In the order they were found.
    [[nodiscard]] const std::vector<Found>& games() const { return games_; }

private:
    void ask(std::int64_t now);
    bool read(std::int64_t now);
    bool forget(std::int64_t now);

    network::Endpoint ask_at_;
    std::optional<network::UdpSocket> socket_;
    std::int64_t next_query_ = 0;
    std::vector<Found> games_;
};

}  // namespace wh::wormnet
