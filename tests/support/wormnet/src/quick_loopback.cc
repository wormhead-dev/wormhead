// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/quick_loopback.hh>

#include <wh/network/socket.hh>
#include <wh/network/tcp_stream.hh>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
// mstcpip.h takes winsock2.h's types.
#include <mstcpip.h>
#else
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif

struct wh::network::test::StreamSocket {
    [[nodiscard]] static Socket::Handle handle(const TcpStream& stream) { return stream.socket_.handle(); }
};

namespace wh::test {

void answer_at_once(const network::TcpStream& stream) {
    const network::Socket::Handle handle = network::test::StreamSocket::handle(stream);
    if (handle == network::Socket::NONE) {
        return;
    }

#ifdef _WIN32
    const auto socket = static_cast<SOCKET>(handle);
    const BOOL on = TRUE;
    // A failure leaves the socket as it was: slower, and no less right.
    static_cast<void>(
        setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), static_cast<int>(sizeof(on))));
    DWORD every_segment = 1;
    DWORD returned = 0;
    static_cast<void>(WSAIoctl(socket, SIO_TCP_SET_ACK_FREQUENCY, &every_segment, sizeof(every_segment), nullptr, 0,
                               &returned, nullptr, nullptr));
#else
    const int on = 1;
    static_cast<void>(setsockopt(static_cast<int>(handle), IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on)));
#endif
}

}  // namespace wh::test
