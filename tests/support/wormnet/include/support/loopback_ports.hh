// SPDX-License-Identifier: GPL-3.0-or-later
// Loopback ports a test hands to what it starts, free when picked and kept
// out of the range the system takes ports from for its own connections.
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/udp_socket.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <set>

namespace wh::test {

// The ports picked: below the system's own range for the local ends of its
// connections (from 49152 on Windows, 32768 on Linux). A port picked there
// was free when picked, but every connection made before it is listened on
// can take it as its own end, a test's or another test run's: a game then
// can't take its port.
inline constexpr std::uint16_t FIRST_PICKED_PORT = 20000;
inline constexpr std::uint16_t PICKED_PORTS = 12000;

// A port of the picked ones that `opens` can open now, starting from where
// the system's own pick `given` falls among them: two runs, given different
// ports, start from different places. A port this process was given before is
// skipped, as it may not be open yet.
template <typename Opens>
[[nodiscard]] std::uint16_t picked_port(std::uint16_t given, const Opens& opens) {
    static std::set<std::uint16_t> handed_out;
    for (std::uint16_t tried = 0; tried < PICKED_PORTS; ++tried) {
        const auto port = static_cast<std::uint16_t>(FIRST_PICKED_PORT + ((given + tried) % PICKED_PORTS));
        if (!handed_out.contains(port) && opens(port)) {
            handed_out.insert(port);
            return port;
        }
    }

    FAIL("no picked port is free");
    return 0;
}

// A TCP port of this machine nobody listens on: it is free again once its
// listener is gone.
[[nodiscard]] inline std::uint16_t free_port() {
    const auto listener = network::TcpListener::open({.address = network::LOOPBACK});
    REQUIRE(listener.has_value());
    const std::optional<network::Endpoint> local = listener.value().local_endpoint();
    REQUIRE(local.has_value());
    return picked_port(local.value().port, [](std::uint16_t port) {
        return network::TcpListener::open({.address = network::LOOPBACK, .port = port}).has_value();
    });
}

// The same for a UDP port.
[[nodiscard]] inline std::uint16_t free_udp_port() {
    const auto socket = network::UdpSocket::open({.address = network::LOOPBACK});
    REQUIRE(socket.has_value());
    const std::optional<network::Endpoint> local = socket.value().local_endpoint();
    REQUIRE(local.has_value());
    return picked_port(local.value().port, [](std::uint16_t port) {
        return network::UdpSocket::open({.address = network::LOOPBACK, .port = port}).has_value();
    });
}

}  // namespace wh::test
