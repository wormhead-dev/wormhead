// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::rle: each code by hand, overlapping copies, and every failure.
#include <wh/assets/pictures/rle.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <numeric>
#include <vector>

namespace rle = wh::assets::rle;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Maps value v to v + 100, so a test sees which pixels went through it.
rle::Dictionary offset_dictionary() {
    rle::Dictionary dictionary{};
    for (std::size_t value = 0; value < dictionary.size(); ++value) {
        dictionary[value] = static_cast<std::uint8_t>(value + 100);
    }

    return dictionary;
}

rle::Decoded decode(const Bytes& stream, std::size_t capacity = 4096) {
    const auto decoded = rle::decode(stream, offset_dictionary(), capacity);
    REQUIRE(decoded.has_value());
    return *decoded;
}

void check_failure(const Bytes& stream, rle::DecodeFailure failure, std::size_t capacity = 4096) {
    const auto decoded = rle::decode(stream, offset_dictionary(), capacity);
    REQUIRE_FALSE(decoded.has_value());
    CHECK(decoded.error() == failure);
}

}  // namespace

TEST_CASE("an end code alone decodes to nothing", "[rle]") {
    const auto decoded = decode({0x80, 0x00});
    CHECK(decoded.pixels.empty());
    CHECK(decoded.stream_size == 2);
}

TEST_CASE("literals go through the dictionary and the stream size stops at the end code", "[rle]") {
    const auto decoded = decode({0x00, 0x05, 0x7F, 0x80, 0x00, 0x33, 0x44});
    CHECK(decoded.pixels == Bytes{100, 105, static_cast<std::uint8_t>(0x7F + 100)});
    CHECK(decoded.stream_size == 5);
}

TEST_CASE("a short copy takes n + 2 pixels from d + 1 back, unmapped", "[rle]") {
    // 0x88 = copy, n = 1, d high bits 0; d = 1: three pixels from two back.
    const auto decoded = decode({0x01, 0x02, 0x88, 0x01, 0x80, 0x00});
    CHECK(decoded.pixels == Bytes{101, 102, 101, 102, 101});
    CHECK(decoded.stream_size == 6);
}

TEST_CASE("a short copy one back repeats the last pixel", "[rle]") {
    // n = 15, d = 0: 17 copies of the pixel before.
    const auto decoded = decode({0x09, 0xF8, 0x00, 0x80, 0x00});
    CHECK(decoded.pixels == Bytes(18, 109));
}

TEST_CASE("a long copy takes the third byte + 18 pixels from d back", "[rle]") {
    // n = 0, d = 2: twenty pixels from two back.
    const auto decoded = decode({0x01, 0x02, 0x80, 0x02, 0x02, 0x80, 0x00});
    Bytes expected{101, 102};

    for (int index = 0; index < 20; ++index) {
        expected.push_back(index % 2 == 0 ? 101 : 102);
    }

    CHECK(decoded.pixels == expected);
    CHECK(decoded.stream_size == 7);
}

TEST_CASE("the distance takes three bits from the lead byte", "[rle]") {
    Bytes stream;

    for (int index = 0; index < 0x300; ++index) {
        stream.push_back(static_cast<std::uint8_t>(index % 0x80));
    }

    // n = 1, d = 0x2FF: three pixels from 0x300 back, the first three.
    stream.insert(stream.end(), {0x8A, 0xFF, 0x80, 0x00});
    const auto decoded = decode(stream);
    REQUIRE(decoded.pixels.size() == 0x303);
    CHECK(decoded.pixels[0x300] == 100);
    CHECK(decoded.pixels[0x302] == 102);
}

TEST_CASE("pixels exactly filling the capacity decode", "[rle]") {
    const auto decoded = decode({0x01, 0x88, 0x00, 0x80, 0x00}, 4);
    CHECK(decoded.pixels == Bytes{101, 101, 101, 101});
}

TEST_CASE("a stream without an end code is truncated", "[rle]") {
    check_failure({}, rle::DecodeFailure::TRUNCATED);
    check_failure({0x01, 0x02}, rle::DecodeFailure::TRUNCATED);
    check_failure({0x01, 0x88}, rle::DecodeFailure::TRUNCATED);
    check_failure({0x01, 0x80, 0x01}, rle::DecodeFailure::TRUNCATED);
}

TEST_CASE("a copy reaching before the first pixel fails", "[rle]") {
    check_failure({0x88, 0x00, 0x80, 0x00}, rle::DecodeFailure::REFERENCE_BEFORE_START);
    check_failure({0x01, 0x80, 0x02, 0x00, 0x80, 0x00}, rle::DecodeFailure::REFERENCE_BEFORE_START);
}

TEST_CASE("pixels past the capacity overflow", "[rle]") {
    check_failure({0x01, 0x02, 0x80, 0x00}, rle::DecodeFailure::OUTPUT_OVERFLOW, 1);
    check_failure({0x01, 0x88, 0x00, 0x80, 0x00}, rle::DecodeFailure::OUTPUT_OVERFLOW, 3);
}
