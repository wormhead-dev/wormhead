// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session::StreamLink -- a session's link over a TCP connection
// the caller carries: the connection's stream as the session sees it, with no
// socket. The bytes that arrive go in through push(), the framed messages the
// session sends and the pongs and wrong-channel notices the stream answers
// come out of take_outgoing(), and the caller says when the connection is
// lost.
//
// A client's match runs on the connection its lobby joined (WA.exe plays the
// match on the lobby's connections), so the link starts from the lobby's
// stream as the start message left it (wh::protocol::lobby::Client::hand_over)
// and gives it back with take_receiver() for the next round's lobby, the lobby
// messages that came during the match kept.
#pragma once

#include <wh/protocol/framing.hh>
#include <wh/protocol/session/session.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::protocol::session {

// The socket errors WA.exe reads after a call: nothing waits (WSAEWOULDBLOCK),
// the socket is closed (WSAENOTSOCK), and the connection reset (WSAECONNRESET).
inline constexpr std::int32_t SOCKET_WOULD_BLOCK = 10035;
inline constexpr std::int32_t SOCKET_CLOSED = 10038;
inline constexpr std::int32_t SOCKET_RESET = 10054;

class StreamLink final : public Link {
public:
    explicit StreamLink(framing::Receiver receiver = framing::Receiver(framing::Channel::LOBBY));

    // Bytes that arrived on the connection, in any chunking.
    void push(std::span<const std::uint8_t> bytes);
    // What the connection is to send, in order: the session's framed
    // messages and the stream's replies.
    [[nodiscard]] std::vector<std::uint8_t> take_outgoing();

    // The bytes the caller's socket has not sent yet, counted in the backlog
    // with what take_outgoing() has not taken.
    void set_unsent(std::int32_t bytes) { unsent_ = bytes; }

    // The connection closed or failed with socket error `error`: messages
    // already in still come, then every call fails with it.
    void lost(std::int32_t error = SOCKET_RESET);

    // The session closed the link, and the reason it gave.
    [[nodiscard]] bool closed() const { return closed_; }

    // True when the session enabled the round channel on this link.
    [[nodiscard]] bool round_transport() const { return close_on_drop_; }

    // True when the session closed a round-channel link, signalling transport
    // adapters to close the underlying socket without affecting WA sessions.
    [[nodiscard]] bool closes_transport() const { return closed_ && close_on_drop_; }

    [[nodiscard]] LeaveReason close_reason() const { return close_reason_; }

    // The stream, for the lobby after the match (the session's destructor
    // has put it back on the lobby channel).
    [[nodiscard]] framing::Receiver take_receiver();

    [[nodiscard]] bool connected() const override;

    [[nodiscard]] bool connecting() const override { return false; }

    [[nodiscard]] std::int32_t send_backlog() const override;
    std::expected<std::vector<std::uint8_t>, std::int32_t> receive(std::size_t capacity) override;
    std::expected<void, std::int32_t> send(std::span<const std::uint8_t> body) override;
    std::int32_t close(LeaveReason reason) override;

    void set_channel(framing::Channel channel) override { receiver_.set_channel(channel); }

    void set_round_transport(bool enabled) override { close_on_drop_ = enabled; }

private:
    void take_replies();

    framing::Receiver receiver_;
    std::vector<std::uint8_t> outgoing_;
    std::int32_t unsent_ = 0;
    std::int32_t error_ = 0;  // the connection's loss, 0 while it is up
    bool closed_ = false;
    bool close_on_drop_ = false;
    LeaveReason close_reason_{};
};

}  // namespace wh::protocol::session
