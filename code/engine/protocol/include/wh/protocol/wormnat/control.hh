// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnat::Control -- a hosted game's link to a WormNAT2 proxy,
// for a host whose game port players cannot reach: the proxy gives the game
// a port of its own, players join there, and the host carries each player's
// connection from the proxy to its game. As the community's WormNAT2 module
// (wkWormNAT2, WormKit, 2009-) does for WA.exe, which has no such code: the
// module watches the Create WA.exe sends and puts the proxy's address in its
// HostIP. Written from what the module does; none of its code.
//   1. The host connects to the proxy's control port (proxy.wormnet.net,
//      9301) and sends nothing.
//   2. The proxy's first 2 bytes are the game's port there (little-endian).
//      The game is advertised at "proxy.wormnet.net:<port>", whatever the
//      port.
//   3. Every later 2 bytes are a player's: the host connects to the proxy
//      on that port, sends nothing first, and carries the bytes both ways
//      between that connection and its game until either side closes.
//   4. The proxy closing the control connection ends it; the players'
//      connections already carried stay.
// A first word of 0 or 0xFFFF lists no game (the module waits forever on 0,
// and 0xFFFF is its own failure mark); a player's port 0 is no connection.
//
// Sans I/O: the control connection's bytes go in, in any chunking; the game's
// port and the players' ports come out. Connecting, carrying and time limits
// are the host's.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::protocol::wormnat {

// The proxy the module connects to, and its control port.
inline constexpr std::string_view PROXY_HOST = "proxy.wormnet.net";
inline constexpr std::uint16_t CONTROL_PORT = 9301;

enum class ControlStep : std::uint8_t {
    WAITING,  // the game's port not read yet
    OPEN,     // the game's port read; players' ports follow
    REFUSED,  // the first word was 0 or 0xFFFF: no game
};

class Control {
public:
    // Bytes the control connection read.
    void received(std::span<const std::uint8_t> bytes);

    [[nodiscard]] ControlStep step() const { return step_; }

    // The game's port at the proxy, once read.
    [[nodiscard]] std::optional<std::uint16_t> game_port() const { return game_port_; }

    // The next player's port to connect to, in the order the proxy sent them.
    [[nodiscard]] std::optional<std::uint16_t> take_player();

private:
    ControlStep step_ = ControlStep::WAITING;
    std::optional<std::uint8_t> low_;
    std::optional<std::uint16_t> game_port_;
    std::deque<std::uint16_t> players_;
};

// The game's address as Create's HostIP gives it: the proxy's name and the
// game's port there, as "proxy.wormnet.net:<port>".
[[nodiscard]] std::string advertised_address(std::string_view proxy, std::uint16_t game_port);

}  // namespace wh::protocol::wormnat
