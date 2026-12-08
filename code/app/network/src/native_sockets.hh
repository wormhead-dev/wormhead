// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The system's IPv4 sockets, none of which waits: POSIX's here
// (posix_sockets.cc), Winsock's through wh-app-windows
// (windows_sockets.cc).
namespace wh::network::native {

enum class Protocol : std::uint8_t {
    TCP,
    UDP,
};

// How a call ended.
enum class Outcome : std::uint8_t {
    DONE,
    PENDING,  // it would have waited: ask again later
    CLOSED,   // the other side closed the connection
    FAILED,
};

struct Transfer {
    Outcome outcome = Outcome::FAILED;
    std::size_t bytes = 0;
};

struct Received {
    Transfer transfer;
    Endpoint from;
};

// Socket::NONE when the system gives none.
[[nodiscard]] Socket::Handle open(Protocol protocol);
void close(Socket::Handle socket);

// DONE, or PENDING while the connection is being made: connected() says how
// it ended.
[[nodiscard]] Outcome connect(Socket::Handle socket, Endpoint to);
[[nodiscard]] Outcome connected(Socket::Handle socket);

[[nodiscard]] Transfer send(Socket::Handle socket, std::span<const std::uint8_t> bytes);
[[nodiscard]] Transfer receive(Socket::Handle socket, std::span<std::uint8_t> into);

// Lets a listener take a port whose last connections are still closing
// down, which POSIX keeps taken for minutes otherwise. Asked before bind().
void allow_port_reuse(Socket::Handle socket);
[[nodiscard]] bool bind(Socket::Handle socket, Endpoint at);
[[nodiscard]] bool listen(Socket::Handle socket);
// Socket::NONE when no connection waits.
[[nodiscard]] Socket::Handle accept(Socket::Handle socket);
[[nodiscard]] std::optional<Endpoint> local_endpoint(Socket::Handle socket);
// The other end of a connection.
[[nodiscard]] std::optional<Endpoint> remote_endpoint(Socket::Handle socket);

[[nodiscard]] bool allow_broadcast(Socket::Handle socket);
[[nodiscard]] Transfer send_to(Socket::Handle socket, Endpoint to, std::span<const std::uint8_t> bytes);
// A datagram longer than `into` fills it and loses the rest.
[[nodiscard]] Received receive_from(Socket::Handle socket, std::span<std::uint8_t> into);

// The host's IPv4 addresses; none when the name is unknown or empty. This
// one waits for the answer.
[[nodiscard]] std::vector<std::uint32_t> resolve(const std::string& host);

// This machine's name, which its own addresses are looked up by; empty when
// the system gives none.
[[nodiscard]] std::string host_name();

}  // namespace wh::network::native
