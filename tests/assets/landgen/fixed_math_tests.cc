// SPDX-License-Identifier: GPL-3.0-or-later
// The generator's integer arithmetic (landgen/fixed_math.hh): wrapping
// operations, the 16.16 divide and the table-driven vector length. The whole
// generator was checked against WA.exe's.
#include <landgen/fixed_math.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>

using namespace wh::assets::landgen;

TEST_CASE("the generator's 32-bit operations wrap as the processor's do", "[landgen]") {
    constexpr std::int32_t MOST = std::numeric_limits<std::int32_t>::max();
    constexpr std::int32_t LEAST = std::numeric_limits<std::int32_t>::min();
    CHECK(wrapping_add(MOST, 1) == LEAST);
    CHECK(wrapping_sub(LEAST, 1) == MOST);
    CHECK(wrapping_mul(0x10000, 0x10000) == 0);
    CHECK(wrapping_abs(-5) == 5);
    CHECK(wrapping_abs(LEAST) == LEAST);
    CHECK(shift_right(-0x100, 8) == -1);
    CHECK(shift_left(0x10000, 16) == 0);
    CHECK(fixed_mul(0x18000, 0x20000) == 0x30000);
    CHECK(fixed_mul(-0x10000, 0x8000) == -0x8000);
}

TEST_CASE("divisions truncate toward zero; a zero divisor gives 0 where WA.exe would fault", "[landgen]") {
    CHECK(divide(7, 2) == 3);
    CHECK(divide(-7, 2) == -3);
    CHECK(divide(7, 0) == 0);
    CHECK(fixed_divide(1, 2) == 0x8000);
    CHECK(fixed_divide(-3, 2) == -0x18000);
    CHECK(fixed_divide(0x10000, 0x10000) == 0x10000);
}

TEST_CASE("the vector length keeps eight significant bits, rounded down", "[landgen]") {
    CHECK(distance(0, 0) == 0);
    CHECK(distance(3, 4) == 5);
    CHECK(distance(0x30000, 0x40000) == 0x50000);
    CHECK(distance(-0x30000, 0x40000) == 0x50000);
    // sqrt(2) * 2^16 = 92681.9: eight significant bits keep 92672.
    CHECK(distance(0x10000, 0x10000) == 92672);
    // Small values: the root of 2 is 1.
    CHECK(distance(1, 1) == 1);
    CHECK(distance(200, 0) == 200);
    // A sum of squares past 2^32 takes the high word's root.
    CHECK(distance(0x7FFF0000, 0) == 0x7F800000);
    CHECK(distance(0x180000, 0x100000) == distance(0x100000, 0x180000));
}
