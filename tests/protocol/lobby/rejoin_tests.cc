// SPDX-License-Identifier: GPL-3.0-or-later
// A player taken back into a battle royale round (rejoin.h): the host's door,
// which takes a seat of the round and refuses anything else; the point in
// pieces; and the player's call, which gathers them and gives the stream to
// the round's session.
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/rejoin.hh>

#include <support/bytes_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace lobby = wh::protocol::lobby;
namespace framing = wh::protocol::framing;
using lobby::CallState;
using lobby::DoorState;
using lobby::Opcode;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;

namespace {

Bytes framed(std::span<const std::uint8_t> message, framing::Channel channel = framing::Channel::LOBBY) {
    return framing::frame(channel, message);
}

Bytes joined(const Bytes& first, const Bytes& second) {
    Bytes bytes = first;
    bytes.insert(bytes.end(), second.begin(), second.end());
    return bytes;
}

// Row 2 seated with token 77, row 3 with 0.
lobby::Seats seats() {
    lobby::Seats seats{};
    seats.at(2) = 77U;
    seats.at(3) = 0U;
    return seats;
}

const Bytes PING = hex("03 00 04 00");
const Bytes PONG = hex("04 00 04 00");
const Bytes CLOSED = framed(lobby::bare(Opcode::GAME_CLOSED));

// A message on the lobby's channel too large to read.
Bytes too_large() { return framed(Bytes(lobby::MAX_MESSAGE_SIZE, 0)); }

// A point of `size` bytes, each its place's low byte.
Bytes point_of(std::size_t size) {
    Bytes point(size);

    for (std::size_t index = 0; index < size; ++index) {
        point[index] = static_cast<std::uint8_t>(index);
    }

    return point;
}

}  // namespace

TEST_CASE("a door takes a connection that names a seat of the round, what came after staying in its stream",
          "[lobby][rejoin]") {
    lobby::RejoinDoor door(seats());
    const Bytes after = framed(hex("01 02 03"));
    const Bytes bytes =
        joined(joined(joined(PING, too_large()), framed(lobby::wormhead_rejoin({.row = 2, .token = 77}))), after);

    // In any chunking.
    for (const std::uint8_t byte : bytes) {
        door.received(std::span(&byte, 1));
    }

    CHECK(door.state() == DoorState::TAKEN);
    CHECK(door.row() == 2U);
    CHECK(door.take_outgoing() == PONG);
    framing::Receiver stream = door.take_stream();
    CHECK(stream.receive(lobby::MAX_MESSAGE_SIZE).value() == hex("01 02 03"));

    // Row 3's token is 0.
    lobby::RejoinDoor zero(seats());
    zero.received(framed(lobby::wormhead_rejoin({.row = 3, .token = 0})));
    CHECK(zero.state() == DoorState::TAKEN);

    // Taken, it waits for the round however long; then the round may refuse it.
    for (std::int32_t pass = 0; pass < lobby::REJOIN_PASSES; ++pass) {
        zero.pass();
    }

    CHECK(zero.state() == DoorState::TAKEN);
    zero.refuse();
    CHECK(zero.state() == DoorState::REFUSED);
    CHECK(zero.take_outgoing() == CLOSED);
}

TEST_CASE("a door refuses a seat not of the round, any other message, or none in time", "[lobby][rejoin]") {
    const auto refused = [](const Bytes& bytes) {
        lobby::RejoinDoor door(seats());
        door.received(bytes);
        const bool closed = door.take_outgoing() == CLOSED;
        return door.state() == DoorState::REFUSED && closed && !door.row().has_value();
    };
    CHECK(refused(framed(lobby::wormhead_rejoin({.row = 2, .token = 78}))));
    CHECK(refused(framed(lobby::wormhead_rejoin({.row = 1, .token = 0}))));
    CHECK(refused(framed(lobby::wormhead_rejoin({.row = -1, .token = 0}))));
    CHECK(refused(framed(lobby::wormhead_rejoin({.row = 13, .token = 0}))));
    CHECK(refused(framed(hex("4B 57 00 00 02 00 00 00 4D 00 00"))));
    CHECK(refused(framed(lobby::word_message(Opcode::WORMHEAD_SEAT, 77))));
    CHECK(refused(framed(hex("4B"))));

    // Nothing more is read once refused, and it is refused once.
    lobby::RejoinDoor door(seats());
    door.received(framed(lobby::bare(Opcode::PING)));
    door.received(framed(lobby::wormhead_rejoin({.row = 2, .token = 77})));
    door.refuse();
    door.pass();
    CHECK(door.state() == DoorState::REFUSED);
    CHECK(door.take_outgoing() == CLOSED);

    // Five seconds to name a seat.
    lobby::RejoinDoor slow(seats());
    slow.received(PING);

    for (std::int32_t pass = 1; pass < lobby::REJOIN_PASSES; ++pass) {
        slow.pass();
    }

    CHECK(slow.state() == DoorState::KNOCKING);
    CHECK(slow.take_outgoing() == PONG);
    slow.pass();
    CHECK(slow.state() == DoorState::REFUSED);
    CHECK(slow.take_outgoing() == CLOSED);
}

TEST_CASE("the point goes in pieces a call gathers, the stream after the last on the game's channel",
          "[lobby][rejoin]") {
    const Bytes point = point_of((2 * lobby::POINT_PIECE_SIZE) + 30000);
    const Bytes pieces = lobby::point_pieces(point);
    const Bytes after = framed(hex("05 06"), framing::Channel::GAME);

    framing::Receiver reader(framing::Channel::LOBBY);
    reader.push(pieces);
    const auto first = lobby::read_wormhead_point(reader.receive(lobby::MAX_MESSAGE_SIZE).value()).value();
    const auto second = lobby::read_wormhead_point(reader.receive(lobby::MAX_MESSAGE_SIZE).value()).value();
    const auto third = lobby::read_wormhead_point(reader.receive(lobby::MAX_MESSAGE_SIZE).value()).value();
    CHECK(first.total == point.size());
    CHECK(first.bytes.size() == lobby::POINT_PIECE_SIZE);
    CHECK(second.offset == lobby::POINT_PIECE_SIZE);
    CHECK(third.offset == 2 * lobby::POINT_PIECE_SIZE);
    CHECK(third.bytes.size() == 30000);
    CHECK_FALSE(reader.receive(lobby::MAX_MESSAGE_SIZE).has_value());

    lobby::RejoinCall call({.row = 2, .token = 77});
    CHECK(call.take_outgoing() == framed(lobby::wormhead_rejoin({.row = 2, .token = 77})));
    const Bytes bytes = joined(joined(joined(PING, too_large()), pieces), after);

    for (std::size_t at = 0; at < bytes.size(); at += 1000) {
        call.received(std::span(bytes).subspan(at, std::min<std::size_t>(1000, bytes.size() - at)));
    }

    CHECK(call.state() == CallState::POINT);
    CHECK(call.point() == point);
    CHECK(call.take_outgoing() == PONG);
    framing::Receiver stream = call.take_stream();
    CHECK(stream.channel() == framing::Channel::GAME);
    CHECK(stream.receive(lobby::MAX_MESSAGE_SIZE).value() == hex("05 06"));

    // Nothing more is taken, and a lost connection leaves the point.
    call.received(pieces);
    call.connection_lost();
    CHECK(call.state() == CallState::POINT);
    CHECK(call.point() == point);

    // An empty point is one piece; one past the most is none.
    lobby::RejoinCall empty({.row = 2, .token = 77});
    empty.received(lobby::point_pieces({}));
    CHECK(empty.state() == CallState::POINT);
    CHECK(empty.point().empty());
    CHECK(lobby::point_pieces(Bytes(lobby::MOST_POINT_BYTES + 1)).empty());
}

TEST_CASE("a call is refused by GAME_CLOSED, any other message, or pieces out of their places", "[lobby][rejoin]") {
    const auto state_after = [](const Bytes& bytes) {
        lobby::RejoinCall call({.row = 2, .token = 77});
        call.received(bytes);
        return call.state();
    };
    CHECK(state_after(CLOSED) == CallState::REFUSED);
    CHECK(state_after(framed(lobby::word_message(Opcode::WORMHEAD_SEAT, 1))) == CallState::REFUSED);
    CHECK(state_after(framed(hex("4C"))) == CallState::REFUSED);
    CHECK(state_after(framed(hex("4C 57 00 00 05 00 00 00 06 00 00 00"))) == CallState::REFUSED);
    // A gap, an overlap, the whole's size changed.
    const Bytes start = framed(lobby::wormhead_point({.total = 6, .offset = 0, .bytes = {1, 2}}));
    CHECK(state_after(start) == CallState::WAITING);
    CHECK(state_after(joined(start, framed(lobby::wormhead_point({.total = 6, .offset = 3, .bytes = {4}})))) ==
          CallState::REFUSED);
    CHECK(state_after(joined(start, framed(lobby::wormhead_point({.total = 6, .offset = 1, .bytes = {2}})))) ==
          CallState::REFUSED);
    CHECK(state_after(joined(start, framed(lobby::wormhead_point({.total = 7, .offset = 2, .bytes = {3}})))) ==
          CallState::REFUSED);
    CHECK(state_after(joined(start, framed(lobby::wormhead_point({.total = 6, .offset = 2, .bytes = {3, 4, 5, 6}})))) ==
          CallState::POINT);

    // A refused call takes nothing more; a lost one is lost.
    lobby::RejoinCall refused({.row = 2, .token = 77});
    refused.received(CLOSED);
    refused.received(lobby::point_pieces(hex("01")));
    refused.connection_lost();
    CHECK(refused.state() == CallState::REFUSED);
    lobby::RejoinCall lost({.row = 2, .token = 77});
    lost.connection_lost();
    CHECK(lost.state() == CallState::LOST);
}
