// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>
#include <wh/network/tcp_stream.hh>

#include <expected>
#include <optional>
#include <utility>

namespace wh::network {

// A TCP port other machines connect to.
class TcpListener {
public:
    // Listens at `at`; ANY_PORT lets the system pick the port.
    [[nodiscard]] static std::expected<TcpListener, OpenError> open(Endpoint at);

    // Where it listens, with the port the system picked.
    [[nodiscard]] std::optional<Endpoint> local_endpoint() const;

    // The next connection waiting, already open; nothing when none waits.
    [[nodiscard]] std::optional<TcpStream> accept();

private:
    explicit TcpListener(Socket&& socket) : socket_(std::move(socket)) {}

    Socket socket_;
};

}  // namespace wh::network
