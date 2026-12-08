// SPDX-License-Identifier: GPL-3.0-or-later
// The length of a 16.16 vector as WA.exe computes it: the 64-bit
// sum of the squares through a table-driven square root that keeps
// eight significant bits of the result.
#pragma once

#include <wh/math/fixed.hh>

#include <cstdint>

namespace wh::math {

// sqrt(value) with eight significant bits, rounded down. The two
// tables it reads are isqrt(16384 + m) and isqrt(2 * (16384 + m)).
[[nodiscard]] std::uint32_t square_root(std::uint64_t value);

// sqrt(dx * dx + dy * dy).
[[nodiscard]] Fixed distance(Fixed dx, Fixed dy);

// The match's distance metric: the vector's length, the vector itself
// turned into a unit vector in place. From logic version 153 a length past
// 2^31 halves the divisor and reports the largest length; before it such a
// length divides
// as negative. A zero vector stays as it is. The length bounds both
// components, so neither division can fault.
Fixed normalize(Fixed& dx, Fixed& dy, std::int32_t logic_version);

}  // namespace wh::math
