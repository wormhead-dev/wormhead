// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session: the packet header, and the frame a flush serializes
// (at stream mode 0), down to WA.exe's overwrite when a command does not fit.
#include <wh/protocol/session/packet.hh>

#include <support/bytes_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <deque>

namespace session = wh::protocol::session;
namespace commands = wh::protocol::commands;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;

namespace {

commands::Command command(commands::Id id, std::initializer_list<std::int32_t> words = {}) {
    commands::Command made;
    made.id = id;
    std::size_t index = 0;

    for (const std::int32_t word : words) {
        made.payload.set_word(index++, word);
    }

    made.payload_size = static_cast<std::uint32_t>(words.size() * 4);
    return made;
}

}  // namespace

TEST_CASE("a packet's header packs the slot, the type and a 24-bit value", "[session]") {
    const session::PacketHeader header{.slot = 3, .type = session::PacketType::BARRIER_ACK, .value = 0x123456};
    CHECK(session::header_word(header) == 0x12345623);
    CHECK(session::packet(header, hex("AA BB")) == hex("23 56 34 12 AA BB"));
    CHECK(session::read_header(hex("23 56 34 12 AA BB")).value() == header);
    CHECK_FALSE(header.data());
    CHECK(session::PacketHeader{.slot = 1, .type = session::PacketType::DATA, .value = 7}.data());

    // The value's bits past 24 are lost as WA.exe shifts them out.
    CHECK(session::header_word({.slot = 0, .type = session::PacketType::DATA, .value = 0x01000002}) == 0x00000200);
    // A packet shorter than its header is ignored.
    CHECK_FALSE(session::read_header(hex("01 02 03")).has_value());
}

TEST_CASE("a frame is its commands encoded one after another", "[session]") {
    std::deque<commands::Command> queue{command(commands::Id::START_CHECKSUM, {0x11223344}),
                                        command(commands::Id::FRAME_END)};
    const Bytes frame = session::serialize_frame(queue, 1017, 500);
    CHECK(frame == hex("09 44 33 22 11 02"));
    CHECK(queue.empty());
}

TEST_CASE("a command the network does not carry adds nothing", "[session]") {
    // Command 0 goes only into routed replays.
    std::deque<commands::Command> queue{command(commands::Id{0}), command(commands::Id::FRAME_END)};
    CHECK(session::serialize_frame(queue, 1017, 500) == hex("02"));
}

TEST_CASE("a block over 0x40C bytes stops the flush and stays queued", "[session]") {
    commands::Command big = command(commands::Id::FRAME_END);
    big.payload_size = 0x409;
    std::deque<commands::Command> queue{command(commands::Id::FRAME_END), big, command(commands::Id::FRAME_END)};
    CHECK(session::serialize_frame(queue, 1017, 500) == hex("02"));
    CHECK(queue.size() == 2);
}

TEST_CASE("a command that does not fit takes a byte off the frame", "[session]") {
    // 6 bytes of room: the checksum (5) fits, the second does not and leaves
    // its opcode at 5; the frame end then overwrites the checksum's last byte.
    std::deque<commands::Command> queue{command(commands::Id::START_CHECKSUM, {0x11223344}),
                                        command(commands::Id::START_CHECKSUM, {0x55667788}),
                                        command(commands::Id::FRAME_END)};
    CHECK(session::serialize_frame(queue, 6, 500) == hex("09 44 33 22 02"));
    CHECK(queue.empty());

    // Once the room is exactly 0 every command takes a byte off.
    // Here the room swings between 0 and 1: off, on, off.
    std::deque<commands::Command> full{command(commands::Id::START_CHECKSUM, {0x11223344}),
                                       command(commands::Id::FRAME_END), command(commands::Id::FRAME_END),
                                       command(commands::Id::FRAME_END)};
    CHECK(session::serialize_frame(full, 5, 500) == hex("09 44 33 22"));

    // At the frame's start the game may crash; the frame
    // stays empty.
    std::deque<commands::Command> none{command(commands::Id::START_CHECKSUM, {1}), command(commands::Id::FRAME_END)};
    CHECK(session::serialize_frame(none, 0, 500).empty());
}
