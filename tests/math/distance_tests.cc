// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math square_root and distance: exact roots within eight significant
// bits, every branch of the normalisation, and the length of vectors.
#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <cstdint>

using wh::math::Fixed;

namespace {

// sqrt(value) rounded down to eight significant bits.
std::uint64_t reference_root(std::uint64_t value) {
    auto root = static_cast<std::uint64_t>(std::sqrt(static_cast<long double>(value)));
    while (root * root > value) {
        --root;
    }
    while ((root + 1) * (root + 1) <= value) {
        ++root;
    }

    const int extra = std::bit_width(root) - 8;
    return extra > 0 ? root >> extra << extra : root;
}

}  // namespace

TEST_CASE("zero and small values", "[distance]") {
    CHECK(wh::math::square_root(0) == 0);
    CHECK(wh::math::square_root(1) == 1);
    CHECK(wh::math::square_root(4) == 2);
    CHECK(wh::math::square_root(15) == 3);
    CHECK(wh::math::square_root(16) == 4);
}

TEST_CASE("the root keeps eight significant bits, rounded down", "[distance]") {
    // Every bit length, both parities, in the low and the high word.
    for (int bits = 1; bits <= 63; ++bits) {
        for (std::uint64_t offset : {0ull, 1ull, 0x1234567ull, 0xFFFFFFFFull}) {
            const std::uint64_t value = (1ull << (bits - 1)) | (offset & ((1ull << (bits - 1)) - 1));
            const std::uint64_t root = wh::math::square_root(value);
            const std::uint64_t expected = reference_root(value);
            INFO("value " << value);
            // The tables round down to their own eight bits, so the result is
            // within one unit of the eighth significant bit of the exact root.
            const int extra = std::bit_width(expected) - 8;
            const std::uint64_t unit = extra > 0 ? 1ull << extra : 1;
            CHECK(root <= expected + unit);
            CHECK(root + unit >= expected);
        }
    }
}

TEST_CASE("squares with at most fifteen significant bits have exact roots", "[distance]") {
    for (std::uint64_t root : {1ull, 3ull, 100ull, 181ull, 181ull << 8, 181ull << 16, 0x80ull << 20}) {
        INFO("root " << root);
        CHECK(wh::math::square_root(root * root) == root);
    }
}

TEST_CASE("bits below the fifteen significant ones are dropped before the root", "[distance]") {
    // 255^2 = 65025 has sixteen significant bits; its last bit is dropped, and
    // isqrt(65024) is 254.
    CHECK(wh::math::square_root(255ull * 255) == 254);
    CHECK(wh::math::square_root((255ull * 255) << 32) == 254u << 16);
}

TEST_CASE("the length of vectors", "[distance]") {
    CHECK(wh::math::distance(Fixed::from_int(3), Fixed::from_int(4)) == Fixed::from_int(5));
    CHECK(wh::math::distance(Fixed::from_int(-3), Fixed::from_int(4)) == Fixed::from_int(5));
    CHECK(wh::math::distance(Fixed(), Fixed()) == Fixed());
    CHECK(wh::math::distance(Fixed::from_int(100), Fixed()) == Fixed::from_int(100));
    // Long vectors still keep eight significant bits.
    CHECK(wh::math::distance(Fixed::from_int(600), Fixed::from_int(800)) == Fixed::from_int(1000));
    // Sub-pixel vectors run through the low word.
    CHECK(wh::math::distance(Fixed::from_raw(3), Fixed::from_raw(4)) == Fixed::from_raw(5));
}

TEST_CASE("normalising turns the vector into a unit vector and gives its length", "[distance]") {
    Fixed dx = Fixed::from_int(3);
    Fixed dy = Fixed::from_int(4);
    CHECK(wh::math::normalize(dx, dy, 400) == Fixed::from_int(5));
    CHECK(dx == Fixed::from_raw(39321));  // 0.6
    CHECK(dy == Fixed::from_raw(52428));  // 0.8
    // A zero vector stays as it is.
    Fixed zero_x;
    Fixed zero_y;
    CHECK(wh::math::normalize(zero_x, zero_y, 400) == Fixed());
    CHECK(zero_x == Fixed());
    CHECK(zero_y == Fixed());
}

TEST_CASE("a length past 2^31 halves the divisor from logic version 153", "[distance]") {
    const Fixed long_x = Fixed::from_raw(0x7FFFFFFF);
    const Fixed long_y = Fixed::from_raw(-0x7FFFFFFF);
    const std::int32_t length = wh::math::distance(long_x, long_y).raw();
    REQUIRE(length < 0);
    // Before 153 the wrapped length divides as it is, negative.
    Fixed old_x = long_x;
    Fixed old_y = long_y;
    CHECK(wh::math::normalize(old_x, old_y, 152) == Fixed::from_raw(length));
    CHECK(old_x == Fixed::from_raw(wh::math::fixed_divide(long_x.raw(), length).value()));
    CHECK(old_x.raw() < 0);
    // From 153 the unsigned length is halved, the quotients too, and the
    // length reported is the largest there is.
    Fixed new_x = long_x;
    Fixed new_y = long_y;
    const auto half = static_cast<std::int32_t>(static_cast<std::uint32_t>(length) >> 1);
    CHECK(wh::math::normalize(new_x, new_y, 153) == Fixed::from_raw(0x7FFFFFFF));
    CHECK(new_x == Fixed::from_raw(wh::math::fixed_divide(long_x.raw(), half).value() / 2));
    CHECK(new_y == Fixed::from_raw(wh::math::fixed_divide(long_y.raw(), half).value() / 2));
    CHECK(new_x.raw() > 0);
    CHECK(new_y.raw() < 0);
}
