// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Windows only: wh-app-windows is built on Windows alone.
//
// Winsock's IPv4 sockets in plain values, none of which waits. Winsock is
// started by the first socket opened or name looked up and never stopped:
// Windows frees it with the process.
namespace wh::windows::sockets {

// Winsock's SOCKET; NO_SOCKET is its INVALID_SOCKET.
using Handle = std::uintptr_t;
inline constexpr Handle NO_SOCKET = ~Handle{0};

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

// An IPv4 address, its first number in the highest byte, and a port.
struct Endpoint {
    std::uint32_t address = 0;
    std::uint16_t port = 0;
};

struct Transfer {
    Outcome outcome = Outcome::FAILED;
    std::size_t bytes = 0;
};

struct Received {
    Transfer transfer;
    Endpoint from;
};

// NO_SOCKET when Winsock gives none.
[[nodiscard]] Handle open(Protocol protocol);
void close(Handle handle);

// DONE, or PENDING while the connection is being made: connected() says how
// it ended.
[[nodiscard]] Outcome connect(Handle handle, Endpoint to);
[[nodiscard]] Outcome connected(Handle handle);

[[nodiscard]] Transfer send(Handle handle, std::span<const std::uint8_t> bytes);
[[nodiscard]] Transfer receive(Handle handle, std::span<std::uint8_t> into);

[[nodiscard]] bool bind(Handle handle, Endpoint at);
[[nodiscard]] bool listen(Handle handle);
// NO_SOCKET when no connection waits.
[[nodiscard]] Handle accept(Handle handle);
[[nodiscard]] std::optional<Endpoint> local_endpoint(Handle handle);
// The other end of a connection.
[[nodiscard]] std::optional<Endpoint> remote_endpoint(Handle handle);

[[nodiscard]] bool allow_broadcast(Handle handle);
[[nodiscard]] Transfer send_to(Handle handle, Endpoint to, std::span<const std::uint8_t> bytes);
// A datagram longer than `into` fills it and loses the rest.
[[nodiscard]] Received receive_from(Handle handle, std::span<std::uint8_t> into);

// The host's IPv4 addresses; none when the name is unknown or empty. This
// one waits for the answer.
[[nodiscard]] std::vector<std::uint32_t> resolve(const std::string& host);

// This machine's name, which its own addresses are looked up by; empty when
// Winsock gives none.
[[nodiscard]] std::string host_name();

}  // namespace wh::windows::sockets
