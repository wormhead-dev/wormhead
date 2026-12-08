// SPDX-License-Identifier: GPL-3.0-or-later
// The wind field's arithmetic (wh/math/wide_float.hh). The vectors above 2^53
// were worked out exactly (Python's Decimal and Fraction); in each the
// integer rounded to a double first gives the neighbouring result.
#include <wh/math/wide_float.hh>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>

using namespace wh::math;

TEST_CASE("the square root of an integer a double holds is the double's", "[wide float]") {
    CHECK(wide_sqrt(0).value() == 0.0);
    CHECK(wide_sqrt(1).value() == 1.0);
    CHECK(wide_sqrt(4).value() == 2.0);
    CHECK(wide_sqrt(144).value() == 12.0);

    for (const std::int64_t value : {2LL, 3LL, 1000003LL, 1234567890123LL, (1LL << 53) - 1}) {
        CHECK(wide_sqrt(value).value() == std::sqrt(static_cast<double>(value)));
    }
}

TEST_CASE("the square root of a larger integer is rounded once, from the whole integer", "[wide float]") {
    CHECK(wide_sqrt(3315913621273690265LL).value() == 0x1.b226e282e6f44p+30);
    CHECK(wide_sqrt(3438195671113076982LL).value() == 0x1.ba15a8935264cp+30);
    CHECK(wide_sqrt(3543620061972152626LL).value() == 0x1.c0cfa9cc13762p+30);
    CHECK(wide_sqrt(std::numeric_limits<std::int64_t>::max()).value() == 0x1.6a09e667f3bcdp+31);
}

TEST_CASE("a negative integer has no square root", "[wide float]") {
    CHECK_FALSE(wide_sqrt(-1).has_value());
    CHECK_FALSE(wide_sqrt(std::numeric_limits<std::int64_t>::min()).has_value());
}

TEST_CASE("a division by a NaN is the NaN, whatever the integer", "[wide float]") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(std::isnan(wide_divide(0, nan)));
    CHECK(std::isnan(wide_divide(-7, nan)));
    CHECK(wide_truncate(wide_divide(7, nan)) == std::numeric_limits<std::int64_t>::min());
}

TEST_CASE("a division is rounded once, from the whole integer", "[wide float]") {
    CHECK(wide_divide(0, 3.0) == 0.0);
    CHECK(wide_divide(10, 4.0) == 2.5);
    CHECK(wide_divide(-10, 4.0) == -2.5);
    CHECK(wide_divide(1, 3.0) == 1.0 / 3.0);
    CHECK(wide_divide(1465345876909658513LL, 0x1.7a6abd9890679p+17) == 0x1.b83ae8a807102p+42);
    CHECK(wide_divide(114455973323805695LL, 0x1.e60057fe52217p+19) == 0x1.ac61c771c3629p+36);
    CHECK(wide_divide(-1166051333553445840LL, 0x1.8d1beecfaa4c7p+19) == -0x1.4dd30827f1130p+40);
    CHECK(wide_divide(std::numeric_limits<std::int64_t>::min(), 2.0) == -0x1p+62);
}

TEST_CASE("a division halfway between two doubles takes the even one", "[wide float]") {
    CHECK(wide_divide((1LL << 53) + 1, 1.0) == 0x1p+53);
    CHECK(wide_divide((1LL << 53) + 3, 1.0) == 0x1.0000000000002p+53);
}

TEST_CASE("a division more than halfway to the next double rounds up to it", "[wide float]") {
    CHECK(wide_divide(2, 3.0) == 0x1.5555555555555p-1);
    CHECK(wide_divide(-2, 3.0) == -0x1.5555555555555p-1);
    // 2^53 + 1.5, between 2^53 and 2^53 + 2.
    CHECK(wide_divide((1LL << 54) + 3, 2.0) == 0x1.0000000000001p+53);
}

TEST_CASE("a conversion to an integer goes toward zero, the least int64 out of range", "[wide float]") {
    CHECK(wide_truncate(2.9) == 2);
    CHECK(wide_truncate(-2.9) == -2);
    CHECK(wide_truncate(-0.5) == 0);
    CHECK(wide_truncate(0x1.fffffffffffffp+62) == 0x7FFFFFFFFFFFFC00LL);
    constexpr std::int64_t LEAST_INT64 = std::numeric_limits<std::int64_t>::min();
    CHECK(wide_truncate(0x1p+63) == LEAST_INT64);
    CHECK(wide_truncate(-0x1p+64) == LEAST_INT64);
    CHECK(wide_truncate(std::numeric_limits<double>::quiet_NaN()) == LEAST_INT64);
}
