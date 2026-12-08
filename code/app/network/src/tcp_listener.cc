// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/tcp_listener.hh>

#include <native_sockets.hh>

#include <utility>

namespace wh::network {

std::expected<TcpListener, OpenError> TcpListener::open(Endpoint at) {
    Socket socket(native::open(native::Protocol::TCP));
    if (!socket.open()) {
        return std::unexpected(OpenError::NO_SOCKET);
    }
    native::allow_port_reuse(socket.handle());
    if (!native::bind(socket.handle(), at)) {
        return std::unexpected(OpenError::NOT_BOUND);
    }
    if (!native::listen(socket.handle())) {
        return std::unexpected(OpenError::NOT_LISTENING);
    }
    return TcpListener(std::move(socket));
}

std::optional<Endpoint> TcpListener::local_endpoint() const { return native::local_endpoint(socket_.handle()); }

std::optional<TcpStream> TcpListener::accept() {
    Socket accepted(native::accept(socket_.handle()));
    if (!accepted.open()) {
        return std::nullopt;
    }
    return TcpStream(std::move(accepted));
}

}  // namespace wh::network
