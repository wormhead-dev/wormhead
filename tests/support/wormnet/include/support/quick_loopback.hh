// SPDX-License-Identifier: GPL-3.0-or-later
// A test's own end of a loopback connection, sending each write at once and,
// on Windows, acknowledging each segment at once. Windows holds a small write back
// while the one before waits for its acknowledgement, and holds an
// acknowledgement back for up to 200 ms, so on loopback a lobby's short
// messages wait on each other. WA.exe sets neither option on its sockets,
// so the app's own end stays as it is: an end that acknowledges at once
// frees the app's writes as well.
#pragma once

#include <wh/network/tcp_stream.hh>

#include <cstddef>

namespace wh::test {

// `stream`'s socket sends at once, and on Windows acknowledges at once, if it
// has one yet.
void answer_at_once(const network::TcpStream& stream);

// Requests a larger socket receive buffer so loopback tests can queue a full
// multi-pass burst before the receiver reads.
void set_receive_buffer(const network::TcpStream& stream, int bytes);

// Bytes currently readable on `stream`'s socket without blocking, or 0 if
// unavailable.
[[nodiscard]] std::size_t readable_bytes(const network::TcpStream& stream);

}  // namespace wh::test
