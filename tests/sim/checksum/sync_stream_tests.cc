// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/checksum/sync_stream.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::sim::SyncStream;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes bytes_of(const SyncStream& stream) { return {stream.bytes().begin(), stream.bytes().end()}; }

// A stream `count` bytes long, left unaligned by single bytes.
SyncStream stream_of_length(std::uint8_t count) {
    SyncStream stream;

    for (std::uint8_t index = 0; index < count; ++index) {
        stream.byte(index);
    }

    return stream;
}

}  // namespace

TEST_CASE("single bytes go where the stream is, without filler", "[sync stream]") {
    SyncStream stream;
    stream.byte(7);
    stream.byte(1);
    stream.byte(7);
    CHECK(bytes_of(stream) == Bytes{7, 1, 7});
}

TEST_CASE("a block is aligned to 4 with 0xFF from every position", "[sync stream]") {
    const Bytes block{0xA0, 0xA1};
    SyncStream at_zero;
    at_zero.block(block);
    CHECK(bytes_of(at_zero) == Bytes{0xA0, 0xA1});

    SyncStream at_one = stream_of_length(1);
    at_one.block(block);
    CHECK(bytes_of(at_one) == Bytes{0, 0xFF, 0xFF, 0xFF, 0xA0, 0xA1});

    SyncStream at_two = stream_of_length(2);
    at_two.block(block);
    CHECK(bytes_of(at_two) == Bytes{0, 1, 0xFF, 0xFF, 0xA0, 0xA1});

    SyncStream at_three = stream_of_length(3);
    at_three.block(block);
    CHECK(bytes_of(at_three) == Bytes{0, 1, 2, 0xFF, 0xA0, 0xA1});
}

TEST_CASE("an empty block still aligns the stream", "[sync stream]") {
    SyncStream stream = stream_of_length(1);
    stream.block({});
    CHECK(bytes_of(stream) == Bytes{0, 0xFF, 0xFF, 0xFF});
}

TEST_CASE("a dword is little-endian and aligned to 4", "[sync stream]") {
    SyncStream stream = stream_of_length(2);
    stream.dword(0x11223344);
    CHECK(bytes_of(stream) == Bytes{0, 1, 0xFF, 0xFF, 0x44, 0x33, 0x22, 0x11});
}

TEST_CASE("a word is little-endian and aligned to 2", "[sync stream]") {
    SyncStream odd = stream_of_length(1);
    odd.word(0xBEEF);
    CHECK(bytes_of(odd) == Bytes{0, 0xFF, 0xEF, 0xBE});

    // Two bytes in, a word needs no filler where a dword would.
    SyncStream even = stream_of_length(2);
    even.word(0xBEEF);
    CHECK(bytes_of(even) == Bytes{0, 1, 0xEF, 0xBE});
}

TEST_CASE("an object header followed by its data", "[sync stream]") {
    // Kind tag, 1, kind tag, the two key bytes, no children (0), then 2 and
    // the class tag: eight single bytes, so the first dword needs no filler
    // and a dword after one more byte needs three.
    SyncStream stream;

    for (const std::uint8_t value : Bytes{7, 1, 7, 3, 9, 0, 2, 7}) {
        stream.byte(value);
    }

    stream.dword(5);
    CHECK(bytes_of(stream) == Bytes{7, 1, 7, 3, 9, 0, 2, 7, 5, 0, 0, 0});

    stream.byte(2);
    stream.dword(6);
    CHECK(bytes_of(stream) == Bytes{7, 1, 7, 3, 9, 0, 2, 7, 5, 0, 0, 0, 2, 0xFF, 0xFF, 0xFF, 6, 0, 0, 0});
}
