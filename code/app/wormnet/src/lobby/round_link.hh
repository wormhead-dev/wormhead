// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/session/stream_link.hh>

#include <cstdint>
#include <span>

namespace wh::wormnet {

// A round's link on one of the lobby's connections: the session's link,
// whose bytes the lobby carries both ways while the round plays, and which
// gives the connection's stream back to the lobby after it.
class RoundLink {
public:
    // `stream` as the lobby handed it over.
    explicit RoundLink(protocol::framing::Receiver stream);

    [[nodiscard]] protocol::session::StreamLink& link() { return link_; }

    // Bytes the connection had for the round before it was handed over.
    void push(std::span<const std::uint8_t> bytes) { link_.push(bytes); }

    // The connection is lost: the session reads what already came, then
    // its calls fail. Once.
    void lose();

    [[nodiscard]] bool lost() const { return lost_; }

    [[nodiscard]] bool closes_transport() const { return link_.closes_transport(); }

    // A frame of the round on `connection`: aborts before updating if the
    // session closed a round-channel link, pulls buffered bytes (up to two
    // read passes for round-channel links), sends outgoing bytes, and reports
    // whether the connection was lost now.
    bool carry(network::TcpStream& connection);

    // The round is played and its session gone: what the session sent last
    // goes out on `connection`, before the lobby's messages, and the stream
    // comes back with what came for the lobby during the round.
    [[nodiscard]] protocol::framing::Receiver take_back(network::TcpStream& connection);

private:
    protocol::session::StreamLink link_;
    bool lost_ = false;
};

}  // namespace wh::wormnet
