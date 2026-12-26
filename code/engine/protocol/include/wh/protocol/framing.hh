// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::framing -- the message framing on every TCP connection of
// WA.exe 3.8.1.
//
// Every message starts with a 4-byte header: the channel (u8), a zero byte,
// and the total length including the header (u16, little endian, at least 4).
// A connection is on one channel at a time:
//   - a message for that channel is delivered;
//   - a ping is answered with a pong;
//   - a lobby or game message for the other channel is answered with a
//     wrong-channel notice, and a lobby message that arrives while the
//     connection is in the game is also kept and delivered, in order, once
//     the connection is back in the lobby;
//   - a header whose length is below 4 is dropped with its 4 bytes, and
//     messages on any other channel are dropped silently.
// The game leaves the second byte of its two replies unset; receivers never
// read it, and the library sends 0 there.
//
// No sockets, clock or global state: bytes go in through push() and replies
// come out of take_replies(); the caller owns the transport.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <span>
#include <vector>

namespace wh::protocol::framing {

inline constexpr std::size_t HEADER_SIZE = 4;
// How many lobby messages a receiver in the game keeps for the lobby's
// return. WA.exe keeps every one; the lobby's own are a few, and a peer that
// sends them for the whole match is held to the newest.
inline constexpr std::size_t KEPT_LOBBY_MESSAGES = 64;

// The channels WA.exe uses. A received header may carry any other value.
enum class Channel : std::uint8_t {
    LOBBY = 1,
    GAME = 2,
    PING = 3,
    PONG = 4,
    WRONG_CHANNEL = 5,
};

// The header and the body. The length field is the low 16 bits of the total,
// as WA.exe stores it, so a body over 65,531 bytes frames wrongly there too.
std::vector<std::uint8_t> frame(Channel channel, std::span<const std::uint8_t> body);

enum class ReceiveError : std::uint8_t {
    NO_MESSAGE,  // nothing complete for the current channel yet
    TOO_LARGE,   // longer than the caller's capacity (see receive)
};

// Reassembles messages from a connection's bytes, as WA.exe peeks at,
// dispatches and receives them.
class Receiver {
public:
    explicit Receiver(Channel channel) : channel_(channel) {}

    void set_channel(Channel channel) { channel_ = channel; }

    [[nodiscard]] Channel channel() const { return channel_; }

    // Bytes that arrived on the connection, in any chunking.
    void push(std::span<const std::uint8_t> bytes);

    // The total length (header included) of the message receive() would
    // deliver next. Everything before it is handled on the way: pings are
    // answered, wrong-channel notices queued, lobby messages kept.
    std::expected<std::size_t, ReceiveError> pending_length();

    // The body of the next message. `capacity` is compared with the total
    // length including the header, as WA.exe does. A kept lobby message that
    // is too large stays kept; a message from the stream that is too large is
    // dropped and its first two payload bytes, if present, are saved for
    // dropped_prefix().
    std::expected<std::vector<std::uint8_t>, ReceiveError> receive(std::size_t capacity);

    // Up to two payload bytes of the oversized frame dropped by the most
    // recent receive() call (empty otherwise). Valid until the next receive().
    [[nodiscard]] std::span<const std::uint8_t> dropped_prefix() const {
        return std::span(dropped_prefix_).first(dropped_prefix_size_);
    }

    // The replies produced so far (pongs and wrong-channel notices), in order,
    // for the caller to send on the same connection.
    std::vector<std::vector<std::uint8_t>> take_replies();

    // Lobby messages kept while the connection was in the game.
    [[nodiscard]] std::size_t kept_count() const { return kept_.size(); }

private:
    bool deliverable();  // decides the complete message at the front of the stream
    void drop(std::size_t count);

    Channel channel_;
    std::vector<std::uint8_t> stream_;                // received, not yet consumed
    std::deque<std::vector<std::uint8_t>> kept_;      // whole lobby messages, header included
    std::vector<std::vector<std::uint8_t>> replies_;
    std::array<std::uint8_t, 2> dropped_prefix_{};
    std::size_t dropped_prefix_size_ = 0;
};

}  // namespace wh::protocol::framing
