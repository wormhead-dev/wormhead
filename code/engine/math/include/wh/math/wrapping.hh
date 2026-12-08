// SPDX-License-Identifier: GPL-3.0-or-later
// Two's-complement 32-bit integer arithmetic, the way WA.exe adds, subtracts,
// multiplies and negates: results wrap instead of overflowing. C++ leaves
// signed overflow undefined, so the simulation does its integer arithmetic
// through these.
#pragma once

#include <cstdint>
#include <limits>
#include <optional>

namespace wh::math {

[[nodiscard]] constexpr std::int32_t wrapping_add(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr std::int32_t wrapping_sub(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

// The low 32 bits of the product (a 32-bit multiply).
[[nodiscard]] constexpr std::int32_t wrapping_mul(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

[[nodiscard]] constexpr std::int32_t wrapping_neg(std::int32_t a) {
    return static_cast<std::int32_t>(0u - static_cast<std::uint32_t>(a));
}

// The magnitude, except that the most negative value stays itself.
[[nodiscard]] constexpr std::int32_t wrapping_abs(std::int32_t a) { return a < 0 ? wrapping_neg(a) : a; }

// A signed divide: the quotient truncated toward zero, or nothing where the
// processor faults -- a zero divisor, or a quotient that does not fit in 32 bits. WA.exe
// would stop there; the simulation reports it instead.
[[nodiscard]] constexpr std::optional<std::int32_t> divide(std::int64_t dividend, std::int32_t divisor) {
    if (divisor == 0) {
        return std::nullopt;
    }

    if (dividend == std::numeric_limits<std::int64_t>::min() && divisor == -1) {
        return std::nullopt;
    }

    const std::int64_t quotient = dividend / divisor;
    if (quotient < std::numeric_limits<std::int32_t>::min() || quotient > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }

    return static_cast<std::int32_t>(quotient);
}

// The 16.16 quotient: (a << 16) / b, the dividend widened to 64 bits.
[[nodiscard]] constexpr std::optional<std::int32_t> fixed_divide(std::int32_t a, std::int32_t b) {
    return divide(static_cast<std::int64_t>(a) * 0x10000, b);
}

}  // namespace wh::math
