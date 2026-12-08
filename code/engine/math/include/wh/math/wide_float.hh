// SPDX-License-Identifier: GPL-3.0-or-later
// The arithmetic of the game's wind field: a 64-bit integer taken whole, then
// one square root or one division rounded once to 53 bits. The result fits a
// double exactly, but the integer need not, and converting it first would
// round twice; so the rounding is worked out on the integers.
#pragma once

#include <cstdint>
#include <optional>

namespace wh::math {

// The square root of the whole integer. A negative integer has none.
[[nodiscard]] std::optional<double> wide_sqrt(std::int64_t value);

// The whole integer divided by a positive, finite double, or by a NaN,
// which it gives back.
[[nodiscard]] double wide_divide(std::int64_t numerator, double denominator);

// The game's conversion to an integer: toward zero, and the least int64 for a
// value out of range or NaN.
[[nodiscard]] std::int64_t wide_truncate(double value);

}  // namespace wh::math
