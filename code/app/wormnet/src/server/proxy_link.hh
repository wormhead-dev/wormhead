// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/wormnat/control.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wh::wormnet {

enum class ProxyStep : std::uint8_t {
    REACHING,     // the game's port is awaited
    OPEN,         // the game has its port, and players are told of
    UNREACHABLE,  // no connection, or it ended before the port came
    REFUSED,      // the proxy gave no port
    TIMED_OUT,    // no port in PROXY_PORT_LIMIT
    LOST,         // the connection ended after the port came
};

// How long the proxy may take to give the game its port. The app's own
// limit: the proxy answers as the connection opens.
inline constexpr std::int64_t PROXY_PORT_LIMIT = 30'000;

// The most players through the proxy that are on their way or wait to be
// taken: a game's seats. One told of beyond them is not connected to.
inline constexpr std::size_t MOST_ARRIVING = protocol::lobby::HOST_SLOTS;

// A hosted game's link to a WormNAT2 proxy, kept as
// protocol::wormnat::Control reads it, over the app's sockets: the control
// connection, and a connection to the proxy for each player it tells of.
class ProxyLink {
public:
    ProxyLink(std::string&& host, std::uint16_t port, std::int64_t now);

    // `taking` is whether the game takes players now. A player told of
    // while it does not is not connected to, and one on the way or waiting
    // to be taken is let go: both stay out.
    void update(std::int64_t now, bool taking);

    [[nodiscard]] ProxyStep step() const { return step_; }

    // The game's port at the proxy, once it came.
    [[nodiscard]] std::optional<std::uint16_t> game_port() const { return words_.game_port(); }

    // The next player's connection, open.
    [[nodiscard]] std::optional<network::TcpStream> take_player();

private:
    void read(network::TcpStream& control, std::int64_t now);
    void reach_players(bool taking);
    void end(ProxyStep step);

    std::string host_;
    std::optional<network::TcpStream> control_;
    protocol::wormnat::Control words_;
    // The players told of, in that order: on their way, or connected and
    // waiting to be taken.
    std::vector<network::TcpStream> players_;
    std::int64_t give_up_;
    ProxyStep step_ = ProxyStep::REACHING;
};

}  // namespace wh::wormnet
