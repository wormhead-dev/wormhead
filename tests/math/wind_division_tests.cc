// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math wind_divide and wind_product: the quotients of whole multiples,
// rounding toward zero on both signs, the folds' distance from the true
// quotient, and the product's carries. The divisions were checked against
// WA.exe's bit for bit inside WA.exe.
#include <wh/math/wind_division.hh>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cstdint>
#include <limits>

using wh::math::Product96;
using wh::math::wind_divide;
using wh::math::wind_product;

namespace {

constexpr std::int64_t DIVISOR_64 = std::int64_t{3} * 0x4000;
constexpr std::int64_t DIVISOR_96 = std::int64_t{3} * 0x40000000;

Product96 words(std::int64_t value) {
    const auto bits = std::bit_cast<std::uint64_t>(value);
    return Product96{.low = static_cast<std::uint32_t>(bits),
                     .middle = static_cast<std::uint32_t>(bits >> 32),
                     .high = value < 0 ? -1 : 0};
}

}  // namespace

TEST_CASE("the 64-bit division divides by 3 * 2^14, toward zero", "[wind_division]") {
    CHECK(wind_divide(std::int64_t{0}) == 0);

    for (const std::int64_t quotient : {1, 2, 7, 1000, 0x10000, 0x7FFFFF}) {
        CHECK(wind_divide(quotient * DIVISOR_64) == quotient);
        CHECK(wind_divide(-quotient * DIVISOR_64) == -quotient);
        CHECK(wind_divide(quotient * DIVISOR_64 + DIVISOR_64 / 2) == quotient);
        CHECK(wind_divide(-quotient * DIVISOR_64 - DIVISOR_64 / 2) == -quotient);
    }

    CHECK(wind_divide(std::int64_t{DIVISOR_64 - 1}) == 0);
    CHECK(wind_divide(std::int64_t{1 - DIVISOR_64}) == 0);
}

TEST_CASE("the 64-bit division stays within one of the true quotient", "[wind_division]") {
    for (std::int64_t value = -0x40000000000; value <= 0x40000000000; value += 0x1234567891) {
        const std::int64_t difference = wind_divide(value) - (value / DIVISOR_64);
        CHECK(difference >= -1);
        CHECK(difference <= 1);
    }
}

TEST_CASE("the 96-bit division divides by 3 * 2^30, toward zero", "[wind_division]") {
    CHECK(wind_divide(Product96{}) == 0);

    for (const std::int64_t quotient : {1, 2, 7, 1000, 0x10000, 0x7FFFFF}) {
        CHECK(wind_divide(words(quotient * DIVISOR_96)) == quotient);
        CHECK(wind_divide(words(-quotient * DIVISOR_96)) == -quotient);
        CHECK(wind_divide(words(quotient * DIVISOR_96 + DIVISOR_96 / 2)) == quotient);
        CHECK(wind_divide(words(-quotient * DIVISOR_96 - DIVISOR_96 / 2)) == -quotient);
    }

    CHECK(wind_divide(words(DIVISOR_96 - 1)) == 0);
    CHECK(wind_divide(words(1 - DIVISOR_96)) == 0);
}

TEST_CASE("the 96-bit division returns its quotient's low word", "[wind_division]") {
    // 3 * 2^62 over 3 * 2^30 is 2^32, whose low word is 0.
    const Product96 large{.low = 0, .middle = 0xC0000000, .high = 0};
    CHECK(wind_divide(large) == 0);
    // Plus 5 * 3 * 2^30: the low word is 5.
    const Product96 larger{.low = 0xC0000000, .middle = 0xC0000003, .high = 0};
    CHECK(wind_divide(larger) == 5);
}

TEST_CASE("the product carries between its words", "[wind_division]") {
    CHECK(std::bit_cast<std::int64_t>((static_cast<std::uint64_t>(wind_product(7, 3).middle) << 32) |
                                      wind_product(7, 3).low) == 21);
    const Product96 negative = wind_product(-2, 3);
    CHECK(negative.low == 0xFFFFFFFAU);
    CHECK(negative.middle == 0xFFFFFFFFU);
    CHECK(negative.high == -1);
    const Product96 wide = wind_product(std::numeric_limits<std::int64_t>::max(), 2);
    CHECK(wide.low == 0xFFFFFFFEU);
    CHECK(wide.middle == 0xFFFFFFFFU);
    CHECK(wide.high == 0);
    const Product96 carried = wind_product(0xFFFFFFFF, 0x10000);
    CHECK(carried.low == 0xFFFF0000U);
    CHECK(carried.middle == 0xFFFFU);
    CHECK(carried.high == 0);
}
