// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- WORMHEAD's own, which no WA.exe sends or reads: a
// player taken back into a battle royale round on a new connection after
// its own was lost (docs/plans/realtime.md BR6b; docs/wh-protocol/hosting.md,
// "Taken back into a round").
//
// As a round of a game with WORMHEAD rules starts, the host gives each
// player a seat (WORMHEAD_SEAT, Host::seats, Client::seat). While the round
// plays, a connection that comes to the host is a RejoinDoor: it has
// REJOIN_PASSES passes to name a seat of the round (WORMHEAD_REJOIN), and is
// refused (GAME_CLOSED) for anything else. A door that took a seat waits for
// the round to take its player back (wh-match-engine's Engine::take_back, at the
// next turn's move); the host then sends the round's point in pieces
// (point_pieces, WORMHEAD_POINT) and the session's packets after them on the
// same connection. The player's side is a RejoinCall: it names its seat
// at once, gathers the pieces, and gives the point and the connection's
// stream, on the game channel, for the round's session.
//
// No sockets or clocks: bytes go in, framed bytes come out, the caller runs
// the passes (10 ms each) and gives up a call as it sees fit.
#pragma once

#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::protocol::lobby {

// The passes a connection at the door has to name its seat: 5 s.
inline constexpr std::int32_t REJOIN_PASSES = GREETING_PASSES;

enum class DoorState : std::uint8_t {
    KNOCKING,  // waiting for the seat
    TAKEN,     // a seat of the round named: the caller takes the player back
    REFUSED,   // the caller closes the connection once what it holds is sent
};

// A connection that came to the host while a round plays.
class RejoinDoor {
public:
    explicit RejoinDoor(const Seats& seats) : seats_(seats) {}

    // Bytes from the connection, in any chunking: the first message is the
    // seat. What comes after it stays in the stream.
    void received(std::span<const std::uint8_t> bytes);
    // The 10 ms pass: a door still knocking after REJOIN_PASSES is refused.
    void pass();
    // The round can take no one back (it ended, or the player is in it
    // again): the door is refused.
    void refuse();

    [[nodiscard]] DoorState state() const { return state_; }

    // The row the seat named, once taken.
    [[nodiscard]] std::optional<std::size_t> row() const { return row_; }

    // Framed bytes for the connection, in order.
    [[nodiscard]] std::vector<std::uint8_t> take_outgoing();
    // Once taken: the connection's stream, with what came after the seat,
    // for the round's session.
    [[nodiscard]] framing::Receiver take_stream();

private:
    void read();

    Seats seats_;
    framing::Receiver stream_{framing::Channel::LOBBY};
    std::vector<std::uint8_t> outgoing_;
    DoorState state_ = DoorState::KNOCKING;
    std::optional<std::size_t> row_;
    std::int32_t passes_ = 0;
};

// The round's point (wh-match-engine's rejoin_point_bytes) as framed WORMHEAD_POINT
// messages, POINT_PIECE_SIZE bytes each at most: what the host sends the
// player taken back before any of the session's packets. None for a point
// over MOST_POINT_BYTES.
[[nodiscard]] std::vector<std::uint8_t> point_pieces(std::span<const std::uint8_t> point);

enum class CallState : std::uint8_t {
    WAITING,  // the seat sent, the point not whole yet
    POINT,    // the point is whole: the round's session goes on the stream
    REFUSED,  // the host took no one back, or sent what is no point
    LOST,     // the connection was lost
};

// A player's call on a new connection to the host of the round it was in.
class RejoinCall {
public:
    // The seat goes out at once (take_outgoing).
    explicit RejoinCall(const Seat& seat);

    // Bytes from the connection, in any chunking. Pieces that overlap, leave
    // a gap, change the whole's size or come after it is whole refuse the
    // call, as anything but a piece or GAME_CLOSED does; bytes after the
    // last piece stay in the stream.
    void received(std::span<const std::uint8_t> bytes);
    void connection_lost();

    [[nodiscard]] CallState state() const { return state_; }

    [[nodiscard]] std::vector<std::uint8_t> take_outgoing();

    // Once the point is whole: its bytes, and the connection's stream on the
    // game channel for the round's session.
    [[nodiscard]] const std::vector<std::uint8_t>& point() const { return point_; }

    [[nodiscard]] framing::Receiver take_stream();

private:
    void read();
    void take_piece(std::span<const std::uint8_t> message);

    framing::Receiver stream_{framing::Channel::LOBBY};
    std::vector<std::uint8_t> outgoing_;
    std::vector<std::uint8_t> point_;
    std::optional<std::uint32_t> total_;
    CallState state_ = CallState::WAITING;
};

}  // namespace wh::protocol::lobby
