// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/sync_stream.hh>
#include <wh/sim/checksum/sync_stream_reader.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

using wh::sim::SyncStream;
using wh::sim::SyncStreamReader;
using Bytes = std::vector<std::uint8_t>;

TEST_CASE("what the writer writes reads back, skipping the filler", "[sync stream reader]") {
    const Bytes block{0xA0, 0xA1, 0xA2};
    SyncStream stream;
    stream.byte(7);
    stream.dword(0x11223344);
    stream.byte(8);
    stream.word(0xBEEF);
    stream.byte(9);
    stream.block(block);
    stream.block({});
    stream.byte(10);

    SyncStreamReader reader(stream.bytes());
    CHECK(reader.byte() == 7);
    CHECK(reader.dword() == 0x11223344u);
    CHECK(reader.byte() == 8);
    CHECK(reader.word() == 0xBEEF);
    CHECK(reader.byte() == 9);
    CHECK(std::ranges::equal(reader.block(block.size()), block));
    CHECK(reader.block(0).empty());
    CHECK(reader.byte() == 10);
    CHECK(reader.at_end());
    CHECK_FALSE(reader.failed());
    CHECK(reader.position() == stream.bytes().size());
}

TEST_CASE("a read past the end fails and returns zeros", "[sync stream reader]") {
    const Bytes three{1, 2, 3};
    SyncStreamReader dword_reader(three);
    CHECK(dword_reader.dword() == 0u);
    CHECK(dword_reader.failed());

    SyncStreamReader word_reader(three);
    CHECK(word_reader.word() == 0x0201);
    CHECK(word_reader.word() == 0);
    CHECK(word_reader.failed());

    SyncStreamReader block_reader(three);
    CHECK(block_reader.block(4).empty());
    CHECK(block_reader.failed());

    SyncStreamReader byte_reader(Bytes{});
    CHECK(byte_reader.byte() == 0);
    CHECK(byte_reader.failed());
}

TEST_CASE("aligning past the end fails even for an empty block", "[sync stream reader]") {
    const Bytes one{5};
    SyncStreamReader reader(one);
    CHECK(reader.byte() == 5);
    // The next multiple of 4 is past the single byte.
    CHECK(reader.block(0).empty());
    CHECK(reader.failed());
}

TEST_CASE("once failed, the reader stays failed", "[sync stream reader]") {
    const Bytes bytes{1, 2, 3, 4};
    SyncStreamReader reader(bytes);
    CHECK(reader.block(8).empty());
    CHECK(reader.failed());
    CHECK(reader.byte() == 0);
    CHECK(reader.position() == 0);
}
