// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::session::BlockQueue: where WA.exe's queue puts each block,
// when it refuses one, and the fill the session's flow control reads.
#include <wh/protocol/session/block_queue.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::protocol::session::BlockQueue;

namespace {

std::vector<std::uint8_t> bytes(std::size_t size, std::uint8_t value = 0xAB) {
    return std::vector<std::uint8_t>(size, value);
}

}  // namespace

TEST_CASE("a block takes its size, an 8-byte header and dword padding", "[session]") {
    CHECK(BlockQueue::stride(0) == 8);
    CHECK(BlockQueue::stride(1) == 12);
    CHECK(BlockQueue::stride(4) == 12);
    CHECK(BlockQueue::stride(5) == 16);
}

TEST_CASE("blocks go one after another and leave oldest first", "[session]") {
    BlockQueue queue(100);
    CHECK(queue.empty());
    CHECK(queue.capacity() == 100);
    REQUIRE(queue.push(bytes(4, 1)));
    REQUIRE(queue.push(bytes(9, 2)));
    CHECK(queue.count() == 2);
    CHECK(queue.write_offset() == 12 + 20);
    CHECK(queue.read_offset() == 0);
    CHECK(queue.front().size() == 4);
    CHECK(queue.block(1)[0] == 2);
    CHECK(queue.used() == 32);
    CHECK(queue.fill() == 32);

    queue.pop();
    CHECK(queue.read_offset() == 12);
    CHECK(queue.front().size() == 9);
    CHECK(queue.fill() == 20);

    // The last block out puts both offsets back at the start.
    queue.pop();
    CHECK(queue.empty());
    CHECK(queue.write_offset() == 0);
    CHECK(queue.read_offset() == 0);
}

TEST_CASE("a block that does not fit at the end goes to the start, if it fits before the oldest", "[session]") {
    BlockQueue queue(64);
    REQUIRE(queue.push(bytes(20)));  // 0..28
    REQUIRE(queue.push(bytes(20)));  // 28..56
    queue.pop();                      // read at 28

    // 56 + 28 reaches past the end: the block goes at 0, below 28.
    REQUIRE(queue.push(bytes(12)));  // 0..20
    CHECK(queue.write_offset() == 20);
    CHECK(queue.used() == 64 - 28 + 20);
    CHECK(queue.fill() == (64 - 28 + 20) * 100 / 64);

    // With the write offset below the read offset, a block must end before
    // the oldest, strictly.
    CHECK_FALSE(queue.push(bytes(0)));  // 20 + 8 = 28, not below 28
    queue.pop();  // read at 0 (the wrapped block)
    CHECK(queue.read_offset() == 0);
    REQUIRE(queue.push(bytes(4)));  // 20..32
    CHECK(queue.write_offset() == 32);
}

TEST_CASE("after the wrap, a block goes between the newest and the oldest", "[session]") {
    BlockQueue queue(64);
    REQUIRE(queue.push(bytes(20)));  // 0..28
    REQUIRE(queue.push(bytes(20)));  // 28..56
    queue.pop();                      // read at 28
    REQUIRE(queue.push(bytes(4)));   // 0..12
    REQUIRE(queue.push(bytes(0)));   // 12..20, below 28
    CHECK(queue.write_offset() == 20);
    CHECK(queue.count() == 3);
}

TEST_CASE("the end and the start both too small refuse the block", "[session]") {
    BlockQueue queue(64);
    REQUIRE(queue.push(bytes(40)));  // 0..48
    // 48 + 20 is past the end, and 20 is not below the read offset 0.
    CHECK_FALSE(queue.push(bytes(12)));
    CHECK(queue.count() == 1);

    // The ring never fills exactly: a block ending at the capacity goes to
    // the start instead.
    BlockQueue exact(32);
    REQUIRE(exact.push(bytes(4)));         // 0..12
    exact.pop();                           // empty: back at 0
    REQUIRE(exact.push(bytes(12)));        // 0..20
    CHECK_FALSE(exact.push(bytes(4)));     // 20 + 12 = 32 reaches the end; 12 is not below 0
}
