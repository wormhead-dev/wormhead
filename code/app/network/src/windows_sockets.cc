// SPDX-License-Identifier: GPL-3.0-or-later
#include <native_sockets.hh>

#include <wh/windows/sockets.hh>

#include <utility>

namespace wh::network::native {

namespace {

namespace winsock = windows::sockets;

static_assert(Socket::NONE == winsock::NO_SOCKET);
static_assert(std::to_underlying(Protocol::TCP) == std::to_underlying(winsock::Protocol::TCP));
static_assert(std::to_underlying(Protocol::UDP) == std::to_underlying(winsock::Protocol::UDP));
static_assert(std::to_underlying(Outcome::DONE) == std::to_underlying(winsock::Outcome::DONE));
static_assert(std::to_underlying(Outcome::PENDING) == std::to_underlying(winsock::Outcome::PENDING));
static_assert(std::to_underlying(Outcome::CLOSED) == std::to_underlying(winsock::Outcome::CLOSED));
static_assert(std::to_underlying(Outcome::FAILED) == std::to_underlying(winsock::Outcome::FAILED));

// The two libraries name the same values.
Outcome outcome(winsock::Outcome value) { return static_cast<Outcome>(std::to_underlying(value)); }

Transfer transfer(winsock::Transfer value) { return {.outcome = outcome(value.outcome), .bytes = value.bytes}; }

winsock::Endpoint endpoint(Endpoint value) { return {.address = value.address, .port = value.port}; }

Endpoint endpoint(winsock::Endpoint value) { return {.address = value.address, .port = value.port}; }

}  // namespace

Socket::Handle open(Protocol protocol) {
    return winsock::open(static_cast<winsock::Protocol>(std::to_underlying(protocol)));
}

void close(Socket::Handle socket) { winsock::close(socket); }

Outcome connect(Socket::Handle socket, Endpoint to) { return outcome(winsock::connect(socket, endpoint(to))); }

Outcome connected(Socket::Handle socket) { return outcome(winsock::connected(socket)); }

Transfer send(Socket::Handle socket, std::span<const std::uint8_t> bytes) {
    return transfer(winsock::send(socket, bytes));
}

Transfer receive(Socket::Handle socket, std::span<std::uint8_t> into) {
    return transfer(winsock::receive(socket, into));
}

// Winsock frees a port with its listener, and its option of the same name
// would let a second listener take a port another holds.
void allow_port_reuse(Socket::Handle /*socket*/) {}

bool bind(Socket::Handle socket, Endpoint at) { return winsock::bind(socket, endpoint(at)); }

bool listen(Socket::Handle socket) { return winsock::listen(socket); }

Socket::Handle accept(Socket::Handle socket) { return winsock::accept(socket); }

std::optional<Endpoint> local_endpoint(Socket::Handle socket) {
    return winsock::local_endpoint(socket).transform([](winsock::Endpoint local) { return endpoint(local); });
}

std::optional<Endpoint> remote_endpoint(Socket::Handle socket) {
    return winsock::remote_endpoint(socket).transform([](winsock::Endpoint remote) { return endpoint(remote); });
}

bool allow_broadcast(Socket::Handle socket) { return winsock::allow_broadcast(socket); }

Transfer send_to(Socket::Handle socket, Endpoint to, std::span<const std::uint8_t> bytes) {
    return transfer(winsock::send_to(socket, endpoint(to), bytes));
}

Received receive_from(Socket::Handle socket, std::span<std::uint8_t> into) {
    const winsock::Received received = winsock::receive_from(socket, into);
    return {.transfer = transfer(received.transfer), .from = endpoint(received.from)};
}

std::vector<std::uint32_t> resolve(const std::string& host) { return winsock::resolve(host); }

std::string host_name() { return winsock::host_name(); }

}  // namespace wh::network::native
