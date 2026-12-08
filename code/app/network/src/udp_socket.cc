// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/udp_socket.hh>

#include <native_sockets.hh>

#include <array>
#include <utility>

namespace wh::network {

std::expected<UdpSocket, OpenError> UdpSocket::open(Endpoint at) {
    Socket socket(native::open(native::Protocol::UDP));
    if (!socket.open()) {
        return std::unexpected(OpenError::NO_SOCKET);
    }
    if (!native::bind(socket.handle(), at)) {
        return std::unexpected(OpenError::NOT_BOUND);
    }
    return UdpSocket(std::move(socket));
}

bool UdpSocket::allow_broadcast() { return native::allow_broadcast(socket_.handle()); }

std::optional<Endpoint> UdpSocket::local_endpoint() const { return native::local_endpoint(socket_.handle()); }

bool UdpSocket::send(Endpoint to, std::span<const std::uint8_t> bytes) {
    const native::Transfer transfer = native::send_to(socket_.handle(), to, bytes);
    return transfer.outcome == native::Outcome::DONE && transfer.bytes == bytes.size();
}

std::optional<Datagram> UdpSocket::receive() {
    // One byte more than the longest datagram kept, to tell a longer one.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): the system writes it before it is read
    std::array<std::uint8_t, MAX_DATAGRAM_SIZE + 1> buffer;
    while (true) {
        const native::Received received = native::receive_from(socket_.handle(), buffer);
        if (received.transfer.outcome != native::Outcome::DONE) {
            return std::nullopt;
        }
        if (received.transfer.bytes > MAX_DATAGRAM_SIZE) {
            continue;
        }
        return Datagram{
            .from = received.from,
            .bytes = {buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(received.transfer.bytes)}};
    }
}

}  // namespace wh::network
