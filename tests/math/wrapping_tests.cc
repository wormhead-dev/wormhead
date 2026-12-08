// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/math/wrapping.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>
#include <utility>

using namespace wh::math;

namespace {

constexpr std::int32_t MAX = std::numeric_limits<std::int32_t>::max();
constexpr std::int32_t MIN = std::numeric_limits<std::int32_t>::min();

}  // namespace

TEST_CASE("sums and differences wrap at 32 bits", "[wrapping]") {
    CHECK(wrapping_add(2, 3) == 5);
    CHECK(wrapping_add(MAX, 1) == MIN);
    CHECK(wrapping_sub(MIN, 1) == MAX);
    CHECK(wrapping_sub(5, 7) == -2);
}

TEST_CASE("a product keeps its low 32 bits", "[wrapping]") {
    CHECK(wrapping_mul(-7, 6) == -42);
    CHECK(wrapping_mul(0x10000, 0x10000) == 0);
    CHECK(wrapping_mul(MAX, 2) == -2);
}

// MSVC 19.51's SSA optimizer at /O2 folded this into (a - b) * 2 and lost
// the wrap (docs/style-guide.md); the inputs are read at run time so that no
// build can fold them away.
TEST_CASE("a wrapped difference multiplied and then divided keeps its wrap", "[wrapping]") {
    const auto [from, to] = GENERATE(std::pair{0, 274029781}, std::pair{-5, 274029776});
    CHECK(wrapping_mul(wrapping_sub(to, from), 100) / 50 == 32663486);
}

TEST_CASE("negating and the magnitude leave the most negative value alone", "[wrapping]") {
    CHECK(wrapping_neg(5) == -5);
    CHECK(wrapping_neg(MIN) == MIN);
    CHECK(wrapping_abs(-9) == 9);
    CHECK(wrapping_abs(9) == 9);
    CHECK(wrapping_abs(MIN) == MIN);
}

TEST_CASE("a division faults where the processor's signed divide would", "[wrapping]") {
    CHECK(divide(7, 2) == 3);
    CHECK(divide(-7, 2) == -3);
    CHECK(divide(std::int64_t{MAX} + 1, -1) == MIN);
    CHECK_FALSE(divide(1, 0).has_value());
    CHECK_FALSE(divide(std::int64_t{MAX} + 1, 1).has_value());
    CHECK_FALSE(divide(std::int64_t{MIN} - 1, 1).has_value());
    CHECK_FALSE(divide(std::numeric_limits<std::int64_t>::min(), -1).has_value());
    CHECK_FALSE(divide(std::numeric_limits<std::int64_t>::min(), 2).has_value());
}

TEST_CASE("a fixed-point quotient widens its dividend", "[wrapping]") {
    CHECK(fixed_divide(1, 2) == 0x8000);
    CHECK(fixed_divide(-3, 2) == -0x18000);
    CHECK(fixed_divide(0x10000, 0x10000) == 0x10000);
    CHECK_FALSE(fixed_divide(0x10000, 1).has_value());
    CHECK_FALSE(fixed_divide(5, 0).has_value());
}
