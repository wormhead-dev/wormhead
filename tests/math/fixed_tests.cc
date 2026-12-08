// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math::Fixed: construction, the integer part, wrapping sums, and the
// product and quotient rounding WA.exe's multiply and divide produce.
#include <wh/math/fixed.hh>

#include <catch2/catch_test_macros.hpp>

using wh::math::Fixed;

TEST_CASE("construction and the integer part", "[fixed]") {
    CHECK(Fixed::from_int(3).raw() == 0x30000);
    CHECK(Fixed::from_int(-2).raw() == -0x20000);
    CHECK(Fixed().raw() == 0);
    CHECK(Fixed::from_raw(0x18000).whole() == 1);
    // Shifting down 16 rounds toward negative infinity.
    CHECK(Fixed::from_raw(-0x8000).whole() == -1);
    CHECK(Fixed::from_raw(-0x10000).whole() == -1);
    CHECK(Fixed::from_raw(-0x10001).whole() == -2);
}

TEST_CASE("sums and differences wrap at 32 bits", "[fixed]") {
    const Fixed largest = Fixed::from_raw(0x7FFFFFFF);
    CHECK((largest + Fixed::from_raw(1)).raw() == static_cast<std::int32_t>(0x80000000));
    CHECK((Fixed::from_raw(static_cast<std::int32_t>(0x80000000)) - Fixed::from_raw(1)).raw() == 0x7FFFFFFF);
    CHECK((-Fixed::from_raw(static_cast<std::int32_t>(0x80000000))).raw() == static_cast<std::int32_t>(0x80000000));
    Fixed accumulated = Fixed::from_int(1);
    accumulated += Fixed::from_int(2);
    accumulated -= Fixed::from_raw(0x8000);
    CHECK(accumulated == Fixed::from_raw(0x28000));
    CHECK(-Fixed::from_int(5) == Fixed::from_int(-5));
}

TEST_CASE("comparisons follow the raw value", "[fixed]") {
    CHECK(Fixed::from_int(-1) < Fixed::from_raw(-1));
    CHECK(Fixed::from_int(2) > Fixed::from_raw(0x1FFFF));
    CHECK(Fixed::from_int(2) >= Fixed::from_raw(0x20000));
}

TEST_CASE("a product keeps bits 16..47 of the signed product", "[fixed]") {
    CHECK(Fixed::from_int(3) * Fixed::from_int(4) == Fixed::from_int(12));
    CHECK(Fixed::from_raw(0x18000) * Fixed::from_raw(0x18000) == Fixed::from_raw(0x24000));
    // The shift rounds toward negative infinity: -1 raw times 1 raw is -1 raw.
    CHECK(Fixed::from_raw(-1) * Fixed::from_raw(1) == Fixed::from_raw(-1));
    CHECK(Fixed::from_raw(1) * Fixed::from_raw(1) == Fixed::from_raw(0));
    CHECK(Fixed::from_int(-3) * Fixed::from_raw(0x8000) == Fixed::from_raw(-0x18000));
    // Overflowing products keep the low 32 bits of the shifted product.
    CHECK((Fixed::from_int(0x4000) * Fixed::from_int(2)).raw() == static_cast<std::int32_t>(0x80000000));
    CHECK((Fixed::from_int(0x4000) * Fixed::from_int(4)).raw() == 0);
}

TEST_CASE("a quotient is (a << 16) / b truncated toward zero", "[fixed]") {
    CHECK(Fixed::from_int(12) / Fixed::from_int(4) == Fixed::from_int(3));
    CHECK(Fixed::from_int(1) / Fixed::from_int(3) == Fixed::from_raw(0x5555));
    CHECK(Fixed::from_int(-1) / Fixed::from_int(3) == Fixed::from_raw(-0x5555));
    CHECK(Fixed::from_raw(-1) / Fixed::from_int(2) == Fixed::from_raw(0));
    CHECK(Fixed::from_int(7) / Fixed::from_int(-2) == Fixed::from_raw(-0x38000));
}
