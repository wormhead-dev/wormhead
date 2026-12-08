// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lzss: hand-checked bit layouts, round trips over every match
// length and window distance, and every decode failure.
#include <wh/protocol/lzss.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace lzss = wh::protocol::lzss;
using Bytes = std::vector<std::uint8_t>;

namespace {

using Output = std::array<std::uint8_t, lzss::MAX_DECODED_SIZE>;

std::expected<std::size_t, lzss::DecodeError> decode(const Bytes& packet, Output& out) {
    return lzss::decompress(packet, out);
}

Bytes round_trip(const Bytes& input) {
    Output out{};
    const auto decoded = decode(lzss::compress(input), out);
    REQUIRE(decoded.has_value());
    return {out.begin(), out.begin() + static_cast<std::ptrdiff_t>(*decoded)};
}

Bytes random_bytes(std::mt19937& rng, std::size_t size, unsigned alphabet) {
    Bytes bytes(size);
    for (auto& byte : bytes) {
        byte = static_cast<std::uint8_t>(rng() % alphabet);
    }

    return bytes;
}

void check_failure(const Bytes& packet, lzss::DecodeFailure failure, std::size_t produced) {
    Output out{};
    const auto decoded = decode(packet, out);
    REQUIRE_FALSE(decoded.has_value());
    CHECK(decoded.error().failure == failure);
    CHECK(decoded.error().produced == produced);
    CHECK(lzss::original_result(decoded) == ~static_cast<std::int32_t>(produced));
}

}  // namespace

TEST_CASE("an empty input is just the end marker", "[lzss]") {
    // Flag 1 and twelve zero bits; the eighth bit fills bit byte 0, so a
    // second bit byte is reserved for the last five.
    CHECK(lzss::compress({}) == Bytes{0x80, 0x00});
    Output out{};
    const auto decoded = decode(Bytes{0x80, 0x00}, out);
    REQUIRE(decoded.has_value());
    CHECK(*decoded == 0);
    CHECK(lzss::original_result(decoded) == 0);
}

TEST_CASE("bit layouts of literals and matches", "[lzss]") {
    // Literal run: flag 0 and count 0 fill bit byte 0 and one bit of bit
    // byte 1, then the raw byte, then the end marker.
    CHECK(lzss::compress(Bytes{0x41}) == Bytes{0x00, 0x40, 0x41, 0x00});
    // "aaaa": a literal, then a short match (code 0001 = length 3, distance code 0).
    CHECK(lzss::compress(Bytes{'a', 'a', 'a', 'a'}) == Bytes{0x00, 0x44, 'a', 0x02, 0x00, 0x00});
    // 19 x 'a': a literal, then the long form (code 0000, distance 1, length - 18 = 0).
    CHECK(lzss::compress(Bytes(19, 'a')) == Bytes{0x00, 0x40, 'a', 0x04, 0x02, 0x00, 0x00});
}

TEST_CASE("every match length and the window edge round-trip", "[lzss]") {
    for (std::size_t run = 1; run <= 300; ++run) {
        Bytes input(run + 1, 0x5A);
        input[0] = 0x01;
        CHECK(round_trip(input) == input);
    }

    for (const std::size_t length : {6u, 9u, 20u, 21u, 22u, 290u, 291u, 600u}) {
        Bytes input(length);

        for (std::size_t index = 0; index < length; ++index) {
            input[index] = static_cast<std::uint8_t>("abc"[index % 3]);
        }

        CHECK(round_trip(input) == input);
    }

    // A repeat 255 bytes back is found; literal runs flush at 256 bytes.
    std::mt19937 rng(1);
    Bytes input = random_bytes(rng, 300, 256);

    for (std::size_t index = 0; index < 4; ++index) {
        input[255 + index] = input[index];
    }

    CHECK(round_trip(input) == input);

    for (const std::size_t size : {255u, 256u, 257u, 511u, 512u, 513u, 1000u, 1024u}) {
        const Bytes random = random_bytes(rng, size, 256);
        CHECK(round_trip(random) == random);
    }
}

TEST_CASE("random inputs round-trip", "[lzss]") {
    std::mt19937 rng(20261005);

    for (int iteration = 0; iteration < 4000; ++iteration) {
        const std::size_t size = rng() % 1025;
        const auto alphabet = static_cast<unsigned>(rng() % 6 == 0 ? 256 : 1 + rng() % 6);
        const Bytes input = random_bytes(rng, size, alphabet);
        CHECK(round_trip(input) == input);
    }
}

TEST_CASE("bytes after the end marker are ignored", "[lzss]") {
    Bytes packet = lzss::compress(Bytes{1, 2, 3, 1, 2, 3});
    packet.insert(packet.end(), {0xFF, 0xFF, 0xFF});
    Output out{};
    const auto decoded = decode(packet, out);
    REQUIRE(decoded.has_value());
    CHECK(*decoded == 6);
    CHECK(lzss::original_result(decoded) == 6);
}

TEST_CASE("decode failures", "[lzss]") {
    // A long run passes 1,024 bytes inside a match (one literal and three
    // 273-byte matches fit), random bytes inside a literal run.
    check_failure(lzss::compress(Bytes(1100, 7)), lzss::DecodeFailure::OUTPUT_LIMIT, 1 + 3 * 273);
    std::mt19937 rng(7);
    check_failure(lzss::compress(random_bytes(rng, 1100, 256)), lzss::DecodeFailure::OUTPUT_LIMIT, 1024);
    // No bytes at all read as ones: a short match whose distance runs out.
    check_failure({}, lzss::DecodeFailure::TRUNCATED_SHORT_MATCH, 0);
    // 1 0001, three distance bits, then nothing.
    check_failure({0x88}, lzss::DecodeFailure::TRUNCATED_SHORT_MATCH, 0);
    // 1 0000, distance 32, then the length runs out.
    check_failure({0x81, 0x00}, lzss::DecodeFailure::TRUNCATED_LONG_MATCH, 0);
    // 0 and seven of the eight count bits.
    check_failure({0x00}, lzss::DecodeFailure::TRUNCATED_LITERAL_RUN, 0);
    // A match of distance 1 before anything was decoded.
    check_failure({0x88, 0x00, 0x00}, lzss::DecodeFailure::DISTANCE_BEFORE_START, 0);
    // A one-byte literal run with no input byte left after it.
    check_failure({0x00, 0x00}, lzss::DecodeFailure::LITERAL_RUN_PAST_INPUT, 0);
}
