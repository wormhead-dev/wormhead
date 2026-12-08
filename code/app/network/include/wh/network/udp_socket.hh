// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace wh::network {

// The longest datagram a socket reads; a longer one is dropped.
inline constexpr std::size_t MAX_DATAGRAM_SIZE = 2048;

struct Datagram {
    Endpoint from;
    std::vector<std::uint8_t> bytes;

    friend bool operator==(const Datagram&, const Datagram&) = default;
};

// A UDP socket that never waits.
class UdpSocket {
public:
    // A socket at `at`; ANY_PORT lets the system pick the port.
    [[nodiscard]] static std::expected<UdpSocket, OpenError> open(Endpoint at);

    // Lets it send to BROADCAST. False when the system refuses.
    [[nodiscard]] bool allow_broadcast();

    // Where it is, with the port the system picked.
    [[nodiscard]] std::optional<Endpoint> local_endpoint() const;

    // False when the system did not take the datagram.
    [[nodiscard]] bool send(Endpoint to, std::span<const std::uint8_t> bytes);

    // The next datagram that arrived; nothing when none waits.
    [[nodiscard]] std::optional<Datagram> receive();

private:
    explicit UdpSocket(Socket&& socket) : socket_(std::move(socket)) {}

    Socket socket_;
};

}  // namespace wh::network
